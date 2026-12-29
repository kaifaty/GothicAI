#include "smallnet.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <unordered_set>

#if (defined(__x86_64__) || defined(_M_X64)) && (defined(__GNUC__) || defined(__clang__))
#  define GOTHIC_SMALLNET_X86_GCC_CLANG 1
#  define GOTHIC_SMALLNET_SSE2 1
#  define GOTHIC_SMALLNET_NEON 0
#  include <immintrin.h>
#elif defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
#  define GOTHIC_SMALLNET_X86_GCC_CLANG 0
#  define GOTHIC_SMALLNET_SSE2 1
#  define GOTHIC_SMALLNET_NEON 0
#  include <emmintrin.h>
#elif defined(__ARM_NEON) && defined(__aarch64__)
#  define GOTHIC_SMALLNET_X86_GCC_CLANG 0
#  define GOTHIC_SMALLNET_SSE2 0
#  define GOTHIC_SMALLNET_NEON 1
#  include <arm_neon.h>
#else
#  define GOTHIC_SMALLNET_X86_GCC_CLANG 0
#  define GOTHIC_SMALLNET_SSE2 0
#  define GOTHIC_SMALLNET_NEON 0
#endif

namespace {
using Json = rapidjson::Value;

[[noreturn]] void fail(const std::string& reason) {
  throw std::runtime_error("small net: "+reason);
  }

const Json& field(const Json& object, const char* name) {
  if(!object.IsObject() || !object.HasMember(name))
    fail(std::string("missing tensor header field: ")+name);
  return object[name];
  }

bool equal(const Json& value, std::string_view expected) {
  return value.IsString() && std::string_view(value.GetString(),value.GetStringLength())==expected;
  }

bool uniqueKeys(const Json& value) {
  if(value.IsObject()) {
    std::unordered_set<std::string> names;
    for(const auto& member:value.GetObject())
      if(!names.emplace(member.name.GetString(),member.name.GetStringLength()).second || !uniqueKeys(member.value))
        return false;
    }
  else if(value.IsArray()) {
    for(const auto& item:value.GetArray())
      if(!uniqueKeys(item))
        return false;
    }
  return true;
  }

void validateLinear(const float* input, const float* output, const SmallNet::Linear& layer) {
  if(layer.inputs==0 || layer.outputs==0 ||
     layer.outputs>std::numeric_limits<size_t>::max()/layer.inputs ||
     layer.weight.size()!=layer.inputs*layer.outputs ||
     layer.bias.size()!=layer.outputs || !input || !output)
    fail("invalid dense layer shape");
  }

inline float applyReluScalar(float value, bool relu) noexcept {
  return relu ? std::max(value,0.f) : value;
  }

float dotScalar(const float* left, const float* right, size_t size) noexcept {
  float a = 0, b = 0, c = 0, d = 0;
  size_t i = 0;
  for(; i+3<size; i+=4) {
    a += left[i]*right[i];
    b += left[i+1]*right[i+1];
    c += left[i+2]*right[i+2];
    d += left[i+3]*right[i+3];
    }
  float result = (a+b)+(c+d);
  for(; i<size; ++i)
    result += left[i]*right[i];
  return result;
  }

#if GOTHIC_SMALLNET_X86_GCC_CLANG
bool hasAvx2Fma() noexcept {
  static const bool supported =
    (__builtin_cpu_supports("avx2")!=0) && (__builtin_cpu_supports("fma")!=0);
  return supported;
  }

__attribute__((target("avx2,fma")))
float hsum256Avx2(__m256 v) noexcept {
  const __m128 lo = _mm256_castps256_ps128(v);
  const __m128 hi = _mm256_extractf128_ps(v,1);
  __m128 s = _mm_add_ps(lo,hi);
  s = _mm_add_ps(s,_mm_movehl_ps(s,s));
  s = _mm_add_ss(s,_mm_shuffle_ps(s,s,1));
  return _mm_cvtss_f32(s);
  }

__attribute__((target("avx2,fma")))
__m128 hsum4x8Avx2(__m256 a0, __m256 a1, __m256 a2, __m256 a3) noexcept {
  const __m256 t0 = _mm256_hadd_ps(a0,a1);
  const __m256 t1 = _mm256_hadd_ps(a2,a3);
  const __m256 t2 = _mm256_hadd_ps(t0,t1);
  return _mm_add_ps(_mm256_castps256_ps128(t2),_mm256_extractf128_ps(t2,1));
  }

__attribute__((target("avx2,fma")))
float dotAvx2Fma(const float* left, const float* right, size_t size) noexcept {
  __m256 acc0 = _mm256_setzero_ps();
  __m256 acc1 = _mm256_setzero_ps();
  size_t i = 0;
  for(; i+15<size; i+=16) {
    acc0 = _mm256_fmadd_ps(_mm256_loadu_ps(left+i),_mm256_loadu_ps(right+i),acc0);
    acc1 = _mm256_fmadd_ps(_mm256_loadu_ps(left+i+8),_mm256_loadu_ps(right+i+8),acc1);
    }
  acc0 = _mm256_add_ps(acc0,acc1);
  for(; i+7<size; i+=8)
    acc0 = _mm256_fmadd_ps(_mm256_loadu_ps(left+i),_mm256_loadu_ps(right+i),acc0);
  float result = hsum256Avx2(acc0);
  for(; i<size; ++i)
    result += left[i]*right[i];
  return result;
  }

__attribute__((target("avx2,fma")))
void linearAvx2Fma(const float* input, float* output, const float* weight, const float* bias,
                   size_t inDim, size_t outDim, bool relu) noexcept {
  const size_t k8 = inDim & ~size_t(7);
  const size_t out8 = outDim & ~size_t(7);
  const size_t out4 = outDim & ~size_t(3);
  const __m256 zero256 = _mm256_setzero_ps();
  const __m128 zero128 = _mm_setzero_ps();

  for(size_t o=0; o<out8; o+=8) {
    const float* w0 = weight+(o+0)*inDim;
    const float* w1 = weight+(o+1)*inDim;
    const float* w2 = weight+(o+2)*inDim;
    const float* w3 = weight+(o+3)*inDim;
    const float* w4 = weight+(o+4)*inDim;
    const float* w5 = weight+(o+5)*inDim;
    const float* w6 = weight+(o+6)*inDim;
    const float* w7 = weight+(o+7)*inDim;

    __m256 a0 = _mm256_setzero_ps(), a1 = _mm256_setzero_ps();
    __m256 a2 = _mm256_setzero_ps(), a3 = _mm256_setzero_ps();
    __m256 a4 = _mm256_setzero_ps(), a5 = _mm256_setzero_ps();
    __m256 a6 = _mm256_setzero_ps(), a7 = _mm256_setzero_ps();
    for(size_t k=0; k<k8; k+=8) {
      const __m256 xv = _mm256_loadu_ps(input+k);
      a0 = _mm256_fmadd_ps(xv,_mm256_loadu_ps(w0+k),a0);
      a1 = _mm256_fmadd_ps(xv,_mm256_loadu_ps(w1+k),a1);
      a2 = _mm256_fmadd_ps(xv,_mm256_loadu_ps(w2+k),a2);
      a3 = _mm256_fmadd_ps(xv,_mm256_loadu_ps(w3+k),a3);
      a4 = _mm256_fmadd_ps(xv,_mm256_loadu_ps(w4+k),a4);
      a5 = _mm256_fmadd_ps(xv,_mm256_loadu_ps(w5+k),a5);
      a6 = _mm256_fmadd_ps(xv,_mm256_loadu_ps(w6+k),a6);
      a7 = _mm256_fmadd_ps(xv,_mm256_loadu_ps(w7+k),a7);
      }
    const __m128 s03 = hsum4x8Avx2(a0,a1,a2,a3);
    const __m128 s47 = hsum4x8Avx2(a4,a5,a6,a7);
    __m256 sum8 = _mm256_insertf128_ps(_mm256_castps128_ps256(s03),s47,1);
    if(k8<inDim) {
      float t0 = 0.f, t1 = 0.f, t2 = 0.f, t3 = 0.f;
      float t4 = 0.f, t5 = 0.f, t6 = 0.f, t7 = 0.f;
      for(size_t k=k8; k<inDim; ++k) {
        const float x = input[k];
        t0 += x*w0[k]; t1 += x*w1[k]; t2 += x*w2[k]; t3 += x*w3[k];
        t4 += x*w4[k]; t5 += x*w5[k]; t6 += x*w6[k]; t7 += x*w7[k];
        }
      const float tail[8] = {t0,t1,t2,t3,t4,t5,t6,t7};
      sum8 = _mm256_add_ps(sum8,_mm256_loadu_ps(tail));
      }
    sum8 = _mm256_add_ps(sum8,_mm256_loadu_ps(bias+o));
    if(relu)
      sum8 = _mm256_max_ps(zero256,sum8); // zero first so NaN propagates
    _mm256_storeu_ps(output+o,sum8);
    }

  if(out8<out4) {
    const size_t o = out8;
    const float* w0 = weight+(o+0)*inDim;
    const float* w1 = weight+(o+1)*inDim;
    const float* w2 = weight+(o+2)*inDim;
    const float* w3 = weight+(o+3)*inDim;
    __m256 a0 = _mm256_setzero_ps(), a1 = _mm256_setzero_ps();
    __m256 a2 = _mm256_setzero_ps(), a3 = _mm256_setzero_ps();
    for(size_t k=0; k<k8; k+=8) {
      const __m256 xv = _mm256_loadu_ps(input+k);
      a0 = _mm256_fmadd_ps(xv,_mm256_loadu_ps(w0+k),a0);
      a1 = _mm256_fmadd_ps(xv,_mm256_loadu_ps(w1+k),a1);
      a2 = _mm256_fmadd_ps(xv,_mm256_loadu_ps(w2+k),a2);
      a3 = _mm256_fmadd_ps(xv,_mm256_loadu_ps(w3+k),a3);
      }
    __m128 s03 = hsum4x8Avx2(a0,a1,a2,a3);
    if(k8<inDim) {
      float t0 = 0.f, t1 = 0.f, t2 = 0.f, t3 = 0.f;
      for(size_t k=k8; k<inDim; ++k) {
        const float x = input[k];
        t0 += x*w0[k]; t1 += x*w1[k]; t2 += x*w2[k]; t3 += x*w3[k];
        }
      s03 = _mm_add_ps(s03,_mm_set_ps(t3,t2,t1,t0));
      }
    s03 = _mm_add_ps(s03,_mm_loadu_ps(bias+o));
    if(relu)
      s03 = _mm_max_ps(zero128,s03);
    _mm_storeu_ps(output+o,s03);
    }

  for(size_t o=out4; o<outDim; ++o) {
    const float value = dotAvx2Fma(input,weight+o*inDim,inDim)+bias[o];
    output[o] = applyReluScalar(value,relu);
    }
  }

__attribute__((target("avx2,fma")))
void linearBatch4Avx2Fma(const float* const* inputs, float* const* outputs,
                         const float* weight, const float* bias,
                         size_t inDim, size_t outDim, bool relu) noexcept {
  const float* in0 = inputs[0];
  const float* in1 = inputs[1];
  const float* in2 = inputs[2];
  const float* in3 = inputs[3];
  float* out0 = outputs[0];
  float* out1 = outputs[1];
  float* out2 = outputs[2];
  float* out3 = outputs[3];
  const size_t k8 = inDim & ~size_t(7);
  const size_t outEven = outDim & ~size_t(1);
  const __m128 zero128 = _mm_setzero_ps();

  for(size_t o=0; o<outEven; o+=2) {
    const float* w0 = weight+o*inDim;
    const float* w1 = w0+inDim;
    __m256 a00 = _mm256_setzero_ps(), a01 = _mm256_setzero_ps(), a02 = _mm256_setzero_ps(), a03 = _mm256_setzero_ps();
    __m256 a10 = _mm256_setzero_ps(), a11 = _mm256_setzero_ps(), a12 = _mm256_setzero_ps(), a13 = _mm256_setzero_ps();
    for(size_t k=0; k<k8; k+=8) {
      const __m256 x0 = _mm256_loadu_ps(in0+k);
      const __m256 x1 = _mm256_loadu_ps(in1+k);
      const __m256 x2 = _mm256_loadu_ps(in2+k);
      const __m256 x3 = _mm256_loadu_ps(in3+k);
      const __m256 wv0 = _mm256_loadu_ps(w0+k);
      const __m256 wv1 = _mm256_loadu_ps(w1+k);
      a00 = _mm256_fmadd_ps(x0,wv0,a00);
      a01 = _mm256_fmadd_ps(x1,wv0,a01);
      a02 = _mm256_fmadd_ps(x2,wv0,a02);
      a03 = _mm256_fmadd_ps(x3,wv0,a03);
      a10 = _mm256_fmadd_ps(x0,wv1,a10);
      a11 = _mm256_fmadd_ps(x1,wv1,a11);
      a12 = _mm256_fmadd_ps(x2,wv1,a12);
      a13 = _mm256_fmadd_ps(x3,wv1,a13);
      }
    __m128 s0 = hsum4x8Avx2(a00,a01,a02,a03);
    __m128 s1 = hsum4x8Avx2(a10,a11,a12,a13);
    if(k8<inDim) {
      float t00 = 0.f, t01 = 0.f, t02 = 0.f, t03 = 0.f;
      float t10 = 0.f, t11 = 0.f, t12 = 0.f, t13 = 0.f;
      for(size_t k=k8; k<inDim; ++k) {
        const float x0 = in0[k], x1 = in1[k], x2 = in2[k], x3 = in3[k];
        const float wk0 = w0[k], wk1 = w1[k];
        t00 += x0*wk0; t01 += x1*wk0; t02 += x2*wk0; t03 += x3*wk0;
        t10 += x0*wk1; t11 += x1*wk1; t12 += x2*wk1; t13 += x3*wk1;
        }
      s0 = _mm_add_ps(s0,_mm_set_ps(t03,t02,t01,t00));
      s1 = _mm_add_ps(s1,_mm_set_ps(t13,t12,t11,t10));
      }
    s0 = _mm_add_ps(s0,_mm_set1_ps(bias[o]));
    s1 = _mm_add_ps(s1,_mm_set1_ps(bias[o+1]));
    if(relu) {
      s0 = _mm_max_ps(zero128,s0);
      s1 = _mm_max_ps(zero128,s1);
      }
    alignas(16) float r0[4], r1[4];
    _mm_store_ps(r0,s0);
    _mm_store_ps(r1,s1);
    out0[o] = r0[0]; out1[o] = r0[1]; out2[o] = r0[2]; out3[o] = r0[3];
    out0[o+1] = r1[0]; out1[o+1] = r1[1]; out2[o+1] = r1[2]; out3[o+1] = r1[3];
    }

  if(outEven<outDim) {
    const size_t o = outEven;
    const float* w0 = weight+o*inDim;
    const float b0 = bias[o];
    out0[o] = applyReluScalar(dotAvx2Fma(in0,w0,inDim)+b0,relu);
    out1[o] = applyReluScalar(dotAvx2Fma(in1,w0,inDim)+b0,relu);
    out2[o] = applyReluScalar(dotAvx2Fma(in2,w0,inDim)+b0,relu);
    out3[o] = applyReluScalar(dotAvx2Fma(in3,w0,inDim)+b0,relu);
    }
  }
#endif

#if GOTHIC_SMALLNET_SSE2
float hsum128Sse2(__m128 v) noexcept {
  const __m128 shuf = _mm_shuffle_ps(v,v,_MM_SHUFFLE(2,3,0,1));
  const __m128 sums = _mm_add_ps(v,shuf);
  const __m128 hi = _mm_movehl_ps(sums,sums);
  return _mm_cvtss_f32(_mm_add_ss(sums,hi));
  }

__m128 hsum4x4Sse2(__m128 a0, __m128 a1, __m128 a2, __m128 a3) noexcept {
  _MM_TRANSPOSE4_PS(a0,a1,a2,a3);
  return _mm_add_ps(_mm_add_ps(a0,a1),_mm_add_ps(a2,a3));
  }

float dotSse2(const float* left, const float* right, size_t size) noexcept {
  __m128 acc0 = _mm_setzero_ps();
  __m128 acc1 = _mm_setzero_ps();
  size_t i = 0;
  for(; i+7<size; i+=8) {
    acc0 = _mm_add_ps(acc0,_mm_mul_ps(_mm_loadu_ps(left+i),_mm_loadu_ps(right+i)));
    acc1 = _mm_add_ps(acc1,_mm_mul_ps(_mm_loadu_ps(left+i+4),_mm_loadu_ps(right+i+4)));
    }
  acc0 = _mm_add_ps(acc0,acc1);
  for(; i+3<size; i+=4)
    acc0 = _mm_add_ps(acc0,_mm_mul_ps(_mm_loadu_ps(left+i),_mm_loadu_ps(right+i)));
  float result = hsum128Sse2(acc0);
  for(; i<size; ++i)
    result += left[i]*right[i];
  return result;
  }

void linearSse2(const float* input, float* output, const float* weight, const float* bias,
                size_t inDim, size_t outDim, bool relu) noexcept {
  const size_t k4 = inDim & ~size_t(3);
  const size_t out4 = outDim & ~size_t(3);
  const __m128 zero = _mm_setzero_ps();

  for(size_t o=0; o<out4; o+=4) {
    const float* w0 = weight+(o+0)*inDim;
    const float* w1 = weight+(o+1)*inDim;
    const float* w2 = weight+(o+2)*inDim;
    const float* w3 = weight+(o+3)*inDim;
    __m128 a0 = _mm_setzero_ps(), a1 = _mm_setzero_ps();
    __m128 a2 = _mm_setzero_ps(), a3 = _mm_setzero_ps();
    for(size_t k=0; k<k4; k+=4) {
      const __m128 xv = _mm_loadu_ps(input+k);
      a0 = _mm_add_ps(a0,_mm_mul_ps(xv,_mm_loadu_ps(w0+k)));
      a1 = _mm_add_ps(a1,_mm_mul_ps(xv,_mm_loadu_ps(w1+k)));
      a2 = _mm_add_ps(a2,_mm_mul_ps(xv,_mm_loadu_ps(w2+k)));
      a3 = _mm_add_ps(a3,_mm_mul_ps(xv,_mm_loadu_ps(w3+k)));
      }
    __m128 s = hsum4x4Sse2(a0,a1,a2,a3);
    if(k4<inDim) {
      float t0 = 0.f, t1 = 0.f, t2 = 0.f, t3 = 0.f;
      for(size_t k=k4; k<inDim; ++k) {
        const float x = input[k];
        t0 += x*w0[k]; t1 += x*w1[k]; t2 += x*w2[k]; t3 += x*w3[k];
        }
      s = _mm_add_ps(s,_mm_set_ps(t3,t2,t1,t0));
      }
    s = _mm_add_ps(s,_mm_loadu_ps(bias+o));
    if(relu)
      s = _mm_max_ps(zero,s);
    _mm_storeu_ps(output+o,s);
    }

  for(size_t o=out4; o<outDim; ++o) {
    const float value = dotSse2(input,weight+o*inDim,inDim)+bias[o];
    output[o] = applyReluScalar(value,relu);
    }
  }

void linearBatch4Sse2(const float* const* inputs, float* const* outputs,
                      const float* weight, const float* bias,
                      size_t inDim, size_t outDim, bool relu) noexcept {
  const float* in0 = inputs[0];
  const float* in1 = inputs[1];
  const float* in2 = inputs[2];
  const float* in3 = inputs[3];
  float* out0 = outputs[0];
  float* out1 = outputs[1];
  float* out2 = outputs[2];
  float* out3 = outputs[3];
  const size_t k4 = inDim & ~size_t(3);
  const size_t outEven = outDim & ~size_t(1);
  const __m128 zero = _mm_setzero_ps();

  for(size_t o=0; o<outEven; o+=2) {
    const float* w0 = weight+o*inDim;
    const float* w1 = w0+inDim;
    __m128 a00 = _mm_setzero_ps(), a01 = _mm_setzero_ps(), a02 = _mm_setzero_ps(), a03 = _mm_setzero_ps();
    __m128 a10 = _mm_setzero_ps(), a11 = _mm_setzero_ps(), a12 = _mm_setzero_ps(), a13 = _mm_setzero_ps();
    for(size_t k=0; k<k4; k+=4) {
      const __m128 x0 = _mm_loadu_ps(in0+k);
      const __m128 x1 = _mm_loadu_ps(in1+k);
      const __m128 x2 = _mm_loadu_ps(in2+k);
      const __m128 x3 = _mm_loadu_ps(in3+k);
      const __m128 wv0 = _mm_loadu_ps(w0+k);
      const __m128 wv1 = _mm_loadu_ps(w1+k);
      a00 = _mm_add_ps(a00,_mm_mul_ps(x0,wv0));
      a01 = _mm_add_ps(a01,_mm_mul_ps(x1,wv0));
      a02 = _mm_add_ps(a02,_mm_mul_ps(x2,wv0));
      a03 = _mm_add_ps(a03,_mm_mul_ps(x3,wv0));
      a10 = _mm_add_ps(a10,_mm_mul_ps(x0,wv1));
      a11 = _mm_add_ps(a11,_mm_mul_ps(x1,wv1));
      a12 = _mm_add_ps(a12,_mm_mul_ps(x2,wv1));
      a13 = _mm_add_ps(a13,_mm_mul_ps(x3,wv1));
      }
    __m128 s0 = hsum4x4Sse2(a00,a01,a02,a03);
    __m128 s1 = hsum4x4Sse2(a10,a11,a12,a13);
    if(k4<inDim) {
      float t00 = 0.f, t01 = 0.f, t02 = 0.f, t03 = 0.f;
      float t10 = 0.f, t11 = 0.f, t12 = 0.f, t13 = 0.f;
      for(size_t k=k4; k<inDim; ++k) {
        const float x0 = in0[k], x1 = in1[k], x2 = in2[k], x3 = in3[k];
        const float wk0 = w0[k], wk1 = w1[k];
        t00 += x0*wk0; t01 += x1*wk0; t02 += x2*wk0; t03 += x3*wk0;
        t10 += x0*wk1; t11 += x1*wk1; t12 += x2*wk1; t13 += x3*wk1;
        }
      s0 = _mm_add_ps(s0,_mm_set_ps(t03,t02,t01,t00));
      s1 = _mm_add_ps(s1,_mm_set_ps(t13,t12,t11,t10));
      }
    s0 = _mm_add_ps(s0,_mm_set1_ps(bias[o]));
    s1 = _mm_add_ps(s1,_mm_set1_ps(bias[o+1]));
    if(relu) {
      s0 = _mm_max_ps(zero,s0);
      s1 = _mm_max_ps(zero,s1);
      }
    alignas(16) float r0[4], r1[4];
    _mm_store_ps(r0,s0);
    _mm_store_ps(r1,s1);
    out0[o] = r0[0]; out1[o] = r0[1]; out2[o] = r0[2]; out3[o] = r0[3];
    out0[o+1] = r1[0]; out1[o+1] = r1[1]; out2[o+1] = r1[2]; out3[o+1] = r1[3];
    }

  if(outEven<outDim) {
    const size_t o = outEven;
    const float* w0 = weight+o*inDim;
    const float b0 = bias[o];
    out0[o] = applyReluScalar(dotSse2(in0,w0,inDim)+b0,relu);
    out1[o] = applyReluScalar(dotSse2(in1,w0,inDim)+b0,relu);
    out2[o] = applyReluScalar(dotSse2(in2,w0,inDim)+b0,relu);
    out3[o] = applyReluScalar(dotSse2(in3,w0,inDim)+b0,relu);
    }
  }
#elif GOTHIC_SMALLNET_NEON
inline float32x4_t hsum4x4Neon(float32x4_t a0, float32x4_t a1, float32x4_t a2, float32x4_t a3) noexcept {
  const float32x4_t s01 = vpaddq_f32(a0,a1);
  const float32x4_t s23 = vpaddq_f32(a2,a3);
  return vpaddq_f32(s01,s23);
  }

float dotNeon(const float* left, const float* right, size_t size) noexcept {
  float32x4_t acc0 = vdupq_n_f32(0.f);
  float32x4_t acc1 = vdupq_n_f32(0.f);
  size_t i = 0;
  for(; i+7<size; i+=8) {
    acc0 = vfmaq_f32(acc0,vld1q_f32(left+i),vld1q_f32(right+i));
    acc1 = vfmaq_f32(acc1,vld1q_f32(left+i+4),vld1q_f32(right+i+4));
    }
  acc0 = vaddq_f32(acc0,acc1);
  for(; i+3<size; i+=4)
    acc0 = vfmaq_f32(acc0,vld1q_f32(left+i),vld1q_f32(right+i));
  float result = vaddvq_f32(acc0);
  for(; i<size; ++i)
    result += left[i]*right[i];
  return result;
  }

void linearNeon(const float* input, float* output, const float* weight, const float* bias,
                size_t inDim, size_t outDim, bool relu) noexcept {
  const size_t k4 = inDim & ~size_t(3);
  const size_t out8 = outDim & ~size_t(7);
  const size_t out4 = outDim & ~size_t(3);
  const float32x4_t zero = vdupq_n_f32(0.f);

  for(size_t o=0; o<out8; o+=8) {
    const float* w0 = weight+(o+0)*inDim;
    const float* w1 = weight+(o+1)*inDim;
    const float* w2 = weight+(o+2)*inDim;
    const float* w3 = weight+(o+3)*inDim;
    const float* w4 = weight+(o+4)*inDim;
    const float* w5 = weight+(o+5)*inDim;
    const float* w6 = weight+(o+6)*inDim;
    const float* w7 = weight+(o+7)*inDim;
    float32x4_t a0 = vdupq_n_f32(0.f), a1 = vdupq_n_f32(0.f);
    float32x4_t a2 = vdupq_n_f32(0.f), a3 = vdupq_n_f32(0.f);
    float32x4_t a4 = vdupq_n_f32(0.f), a5 = vdupq_n_f32(0.f);
    float32x4_t a6 = vdupq_n_f32(0.f), a7 = vdupq_n_f32(0.f);
    for(size_t k=0; k<k4; k+=4) {
      const float32x4_t xv = vld1q_f32(input+k);
      a0 = vfmaq_f32(a0,xv,vld1q_f32(w0+k));
      a1 = vfmaq_f32(a1,xv,vld1q_f32(w1+k));
      a2 = vfmaq_f32(a2,xv,vld1q_f32(w2+k));
      a3 = vfmaq_f32(a3,xv,vld1q_f32(w3+k));
      a4 = vfmaq_f32(a4,xv,vld1q_f32(w4+k));
      a5 = vfmaq_f32(a5,xv,vld1q_f32(w5+k));
      a6 = vfmaq_f32(a6,xv,vld1q_f32(w6+k));
      a7 = vfmaq_f32(a7,xv,vld1q_f32(w7+k));
      }
    float32x4_t s0 = hsum4x4Neon(a0,a1,a2,a3);
    float32x4_t s1 = hsum4x4Neon(a4,a5,a6,a7);
    if(k4<inDim) {
      float t0 = 0.f, t1 = 0.f, t2 = 0.f, t3 = 0.f;
      float t4 = 0.f, t5 = 0.f, t6 = 0.f, t7 = 0.f;
      for(size_t k=k4; k<inDim; ++k) {
        const float x = input[k];
        t0 += x*w0[k]; t1 += x*w1[k]; t2 += x*w2[k]; t3 += x*w3[k];
        t4 += x*w4[k]; t5 += x*w5[k]; t6 += x*w6[k]; t7 += x*w7[k];
        }
      const float tail0[4] = {t0,t1,t2,t3};
      const float tail1[4] = {t4,t5,t6,t7};
      s0 = vaddq_f32(s0,vld1q_f32(tail0));
      s1 = vaddq_f32(s1,vld1q_f32(tail1));
      }
    s0 = vaddq_f32(s0,vld1q_f32(bias+o));
    s1 = vaddq_f32(s1,vld1q_f32(bias+o+4));
    if(relu) {
      s0 = vmaxq_f32(s0,zero);
      s1 = vmaxq_f32(s1,zero);
      }
    vst1q_f32(output+o,s0);
    vst1q_f32(output+o+4,s1);
    }

  if(out8<out4) {
    const size_t o = out8;
    const float* w0 = weight+(o+0)*inDim;
    const float* w1 = weight+(o+1)*inDim;
    const float* w2 = weight+(o+2)*inDim;
    const float* w3 = weight+(o+3)*inDim;
    float32x4_t a0 = vdupq_n_f32(0.f), a1 = vdupq_n_f32(0.f);
    float32x4_t a2 = vdupq_n_f32(0.f), a3 = vdupq_n_f32(0.f);
    for(size_t k=0; k<k4; k+=4) {
      const float32x4_t xv = vld1q_f32(input+k);
      a0 = vfmaq_f32(a0,xv,vld1q_f32(w0+k));
      a1 = vfmaq_f32(a1,xv,vld1q_f32(w1+k));
      a2 = vfmaq_f32(a2,xv,vld1q_f32(w2+k));
      a3 = vfmaq_f32(a3,xv,vld1q_f32(w3+k));
      }
    float32x4_t s0 = hsum4x4Neon(a0,a1,a2,a3);
    if(k4<inDim) {
      float t0 = 0.f, t1 = 0.f, t2 = 0.f, t3 = 0.f;
      for(size_t k=k4; k<inDim; ++k) {
        const float x = input[k];
        t0 += x*w0[k]; t1 += x*w1[k]; t2 += x*w2[k]; t3 += x*w3[k];
        }
      const float tail0[4] = {t0,t1,t2,t3};
      s0 = vaddq_f32(s0,vld1q_f32(tail0));
      }
    s0 = vaddq_f32(s0,vld1q_f32(bias+o));
    if(relu)
      s0 = vmaxq_f32(s0,zero);
    vst1q_f32(output+o,s0);
    }

  for(size_t o=out4; o<outDim; ++o) {
    const float value = dotNeon(input,weight+o*inDim,inDim)+bias[o];
    output[o] = applyReluScalar(value,relu);
    }
  }

void linearBatch4Neon(const float* const* inputs, float* const* outputs,
                      const float* weight, const float* bias,
                      size_t inDim, size_t outDim, bool relu) noexcept {
  const float* in0 = inputs[0];
  const float* in1 = inputs[1];
  const float* in2 = inputs[2];
  const float* in3 = inputs[3];
  float* out0 = outputs[0];
  float* out1 = outputs[1];
  float* out2 = outputs[2];
  float* out3 = outputs[3];
  const size_t k4 = inDim & ~size_t(3);
  const size_t out4 = outDim & ~size_t(3);
  const float32x4_t zero = vdupq_n_f32(0.f);

  for(size_t o=0; o<out4; o+=4) {
    const float* w0 = weight+(o+0)*inDim;
    const float* w1 = weight+(o+1)*inDim;
    const float* w2 = weight+(o+2)*inDim;
    const float* w3 = weight+(o+3)*inDim;
    float32x4_t a00 = vdupq_n_f32(0.f), a01 = vdupq_n_f32(0.f), a02 = vdupq_n_f32(0.f), a03 = vdupq_n_f32(0.f);
    float32x4_t a10 = vdupq_n_f32(0.f), a11 = vdupq_n_f32(0.f), a12 = vdupq_n_f32(0.f), a13 = vdupq_n_f32(0.f);
    float32x4_t a20 = vdupq_n_f32(0.f), a21 = vdupq_n_f32(0.f), a22 = vdupq_n_f32(0.f), a23 = vdupq_n_f32(0.f);
    float32x4_t a30 = vdupq_n_f32(0.f), a31 = vdupq_n_f32(0.f), a32 = vdupq_n_f32(0.f), a33 = vdupq_n_f32(0.f);
    for(size_t k=0; k<k4; k+=4) {
      const float32x4_t x0 = vld1q_f32(in0+k);
      const float32x4_t x1 = vld1q_f32(in1+k);
      const float32x4_t x2 = vld1q_f32(in2+k);
      const float32x4_t x3 = vld1q_f32(in3+k);
      const float32x4_t wv0 = vld1q_f32(w0+k);
      const float32x4_t wv1 = vld1q_f32(w1+k);
      const float32x4_t wv2 = vld1q_f32(w2+k);
      const float32x4_t wv3 = vld1q_f32(w3+k);
      a00 = vfmaq_f32(a00,x0,wv0); a01 = vfmaq_f32(a01,x1,wv0); a02 = vfmaq_f32(a02,x2,wv0); a03 = vfmaq_f32(a03,x3,wv0);
      a10 = vfmaq_f32(a10,x0,wv1); a11 = vfmaq_f32(a11,x1,wv1); a12 = vfmaq_f32(a12,x2,wv1); a13 = vfmaq_f32(a13,x3,wv1);
      a20 = vfmaq_f32(a20,x0,wv2); a21 = vfmaq_f32(a21,x1,wv2); a22 = vfmaq_f32(a22,x2,wv2); a23 = vfmaq_f32(a23,x3,wv2);
      a30 = vfmaq_f32(a30,x0,wv3); a31 = vfmaq_f32(a31,x1,wv3); a32 = vfmaq_f32(a32,x2,wv3); a33 = vfmaq_f32(a33,x3,wv3);
      }
    float32x4_t s0 = hsum4x4Neon(a00,a01,a02,a03);
    float32x4_t s1 = hsum4x4Neon(a10,a11,a12,a13);
    float32x4_t s2 = hsum4x4Neon(a20,a21,a22,a23);
    float32x4_t s3 = hsum4x4Neon(a30,a31,a32,a33);
    if(k4<inDim) {
      float t0[4]{}, t1[4]{}, t2[4]{}, t3[4]{};
      for(size_t k=k4; k<inDim; ++k) {
        const float x0 = in0[k], x1 = in1[k], x2 = in2[k], x3 = in3[k];
        const float wk0 = w0[k], wk1 = w1[k], wk2 = w2[k], wk3 = w3[k];
        t0[0] += x0*wk0; t0[1] += x1*wk0; t0[2] += x2*wk0; t0[3] += x3*wk0;
        t1[0] += x0*wk1; t1[1] += x1*wk1; t1[2] += x2*wk1; t1[3] += x3*wk1;
        t2[0] += x0*wk2; t2[1] += x1*wk2; t2[2] += x2*wk2; t2[3] += x3*wk2;
        t3[0] += x0*wk3; t3[1] += x1*wk3; t3[2] += x2*wk3; t3[3] += x3*wk3;
        }
      s0 = vaddq_f32(s0,vld1q_f32(t0));
      s1 = vaddq_f32(s1,vld1q_f32(t1));
      s2 = vaddq_f32(s2,vld1q_f32(t2));
      s3 = vaddq_f32(s3,vld1q_f32(t3));
      }
    s0 = vaddq_f32(s0,vdupq_n_f32(bias[o+0]));
    s1 = vaddq_f32(s1,vdupq_n_f32(bias[o+1]));
    s2 = vaddq_f32(s2,vdupq_n_f32(bias[o+2]));
    s3 = vaddq_f32(s3,vdupq_n_f32(bias[o+3]));
    if(relu) {
      s0 = vmaxq_f32(s0,zero);
      s1 = vmaxq_f32(s1,zero);
      s2 = vmaxq_f32(s2,zero);
      s3 = vmaxq_f32(s3,zero);
      }
    float r0[4], r1[4], r2[4], r3[4];
    vst1q_f32(r0,s0); vst1q_f32(r1,s1); vst1q_f32(r2,s2); vst1q_f32(r3,s3);
    out0[o+0] = r0[0]; out1[o+0] = r0[1]; out2[o+0] = r0[2]; out3[o+0] = r0[3];
    out0[o+1] = r1[0]; out1[o+1] = r1[1]; out2[o+1] = r1[2]; out3[o+1] = r1[3];
    out0[o+2] = r2[0]; out1[o+2] = r2[1]; out2[o+2] = r2[2]; out3[o+2] = r2[3];
    out0[o+3] = r3[0]; out1[o+3] = r3[1]; out2[o+3] = r3[2]; out3[o+3] = r3[3];
    }

  for(size_t o=out4; o<outDim; ++o) {
    const float* w0 = weight+o*inDim;
    const float b0 = bias[o];
    out0[o] = applyReluScalar(dotNeon(in0,w0,inDim)+b0,relu);
    out1[o] = applyReluScalar(dotNeon(in1,w0,inDim)+b0,relu);
    out2[o] = applyReluScalar(dotNeon(in2,w0,inDim)+b0,relu);
    out3[o] = applyReluScalar(dotNeon(in3,w0,inDim)+b0,relu);
    }
  }
#else
void linearScalar(const float* input, float* output, const float* weight, const float* bias,
                  size_t inDim, size_t outDim, bool relu) noexcept {
  for(size_t o=0; o<outDim; ++o) {
    const float value = dotScalar(input,weight+o*inDim,inDim)+bias[o];
    output[o] = applyReluScalar(value,relu);
    }
  }
#endif

} // namespace

SmallNet::TensorFile::TensorFile(const std::filesystem::path& path) {
  static_assert(sizeof(float)==4 && std::numeric_limits<float>::is_iec559,
                "small nets require IEEE-754 float32");
  std::ifstream stream(path,std::ios::binary);
  if(!stream)
    fail("cannot open weight file: "+path.string());
  std::string line;
  char byte = 0;
  bool newline = false;
  while(line.size()<1024*1024 && stream.get(byte)) {
    if(byte=='\n') {
      newline = true;
      break;
      }
    line.push_back(byte);
    }
  if(!newline || line.size()>=1024*1024)
    fail("weight file has no bounded JSON header line");
  header.Parse<rapidjson::kParseValidateEncodingFlag | rapidjson::kParseFullPrecisionFlag>(line.data(),line.size());
  if(header.HasParseError() || !header.IsObject() || !uniqueKeys(header))
    fail("invalid tensor JSON header (object with unique keys required)");
  if(!equal(field(header,"byte_order"),"little"))
    fail("unsupported tensor byte order");
  if(!equal(field(header,"offset_origin"),"first byte after JSON header newline"))
    fail("unsupported tensor offset origin");

  const std::vector<unsigned char> payload{std::istreambuf_iterator<char>(stream),std::istreambuf_iterator<char>()};
  if(stream.bad())
    fail("cannot read weight payload: "+path.string());
  const auto& dataBytes = field(header,"data_nbytes");
  if(!dataBytes.IsUint64() || dataBytes.GetUint64()!=payload.size())
    fail("data_nbytes differs from payload length (truncated or extra data)");
  const auto& entries = field(header,"tensors");
  if(!entries.IsArray())
    fail("tensor list required");
  size_t offset = 0;
  for(const auto& entry:entries.GetArray()) {
    const auto& jsonName = field(entry,"name");
    if(!jsonName.IsString())
      fail("tensor name must be a string");
    const std::string name(jsonName.GetString(),jsonName.GetStringLength());
    if(tensors.count(name)!=0)
      fail("duplicate tensor name: "+name);
    const auto& shape = field(entry,"shape");
    if(!shape.IsArray() || shape.Empty())
      fail("invalid tensor shape: "+name);
    if(!equal(field(entry,"dtype"),"float32"))
      fail("unsupported tensor dtype: "+name);
    Tensor value;
    size_t count = 1;
    for(const auto& dimension:shape.GetArray()) {
      if(!dimension.IsUint64() || dimension.GetUint64()==0 ||
         dimension.GetUint64()>std::numeric_limits<size_t>::max()/count)
        fail("invalid tensor shape: "+name);
      const auto size = size_t(dimension.GetUint64());
      count *= size;
      value.shape.push_back(size);
      }
    if(count>std::numeric_limits<size_t>::max()/4)
      fail("tensor byte count overflow: "+name);
    const size_t bytes = count*4;
    const auto& jsonOffset = field(entry,"offset");
    if(!jsonOffset.IsUint64() || jsonOffset.GetUint64()!=offset)
      fail("invalid tensor offset: "+name);
    if(bytes>payload.size()-offset)
      fail("truncated tensor: "+name);
    if(entry.HasMember("nbytes") && (!entry["nbytes"].IsUint64() || entry["nbytes"].GetUint64()!=bytes))
      fail("invalid tensor nbytes: "+name);
    value.values.resize(count);
    for(size_t i=0; i<count; ++i) {
      const auto* p = payload.data()+offset+4*i;
      const uint32_t bits = uint32_t(p[0]) | (uint32_t(p[1])<<8) | (uint32_t(p[2])<<16) | (uint32_t(p[3])<<24);
      std::memcpy(&value.values[i],&bits,sizeof(bits));
      if(!std::isfinite(value.values[i]))
        fail("nonfinite tensor: "+name);
      }
    offset += bytes;
    tensors.emplace(name,std::move(value));
    }
  if(offset!=payload.size())
    fail("data_nbytes differs from tensor byte count");
  }

const SmallNet::Tensor& SmallNet::TensorFile::tensor(const std::string& name, std::initializer_list<size_t> shape) const {
  const auto found = tensors.find(name);
  if(found==tensors.end())
    fail("missing tensor: "+name);
  if(found->second.shape!=std::vector<size_t>(shape))
    fail("tensor shape mismatch: "+name);
  return found->second;
  }

const char* SmallNet::simdBackendName() noexcept {
#if GOTHIC_SMALLNET_X86_GCC_CLANG
  return hasAvx2Fma() ? "avx2+fma" : "sse2";
#elif GOTHIC_SMALLNET_SSE2
  return "sse2";
#elif GOTHIC_SMALLNET_NEON
  return "neon";
#else
  return "scalar";
#endif
  }

float SmallNet::dot(const float* left, const float* right, size_t size) noexcept {
  if(size==0 || !left || !right)
    return 0.f;
#if GOTHIC_SMALLNET_X86_GCC_CLANG
  if(hasAvx2Fma())
    return dotAvx2Fma(left,right,size);
  return dotSse2(left,right,size);
#elif GOTHIC_SMALLNET_SSE2
  return dotSse2(left,right,size);
#elif GOTHIC_SMALLNET_NEON
  return dotNeon(left,right,size);
#else
  return dotScalar(left,right,size);
#endif
  }

void SmallNet::linear(const float* input, float* output, const Linear& layer, bool relu) {
  validateLinear(input,output,layer);
#if GOTHIC_SMALLNET_X86_GCC_CLANG
  if(hasAvx2Fma()) {
    linearAvx2Fma(input,output,layer.weight.data(),layer.bias.data(),layer.inputs,layer.outputs,relu);
    return;
    }
  linearSse2(input,output,layer.weight.data(),layer.bias.data(),layer.inputs,layer.outputs,relu);
#elif GOTHIC_SMALLNET_SSE2
  linearSse2(input,output,layer.weight.data(),layer.bias.data(),layer.inputs,layer.outputs,relu);
#elif GOTHIC_SMALLNET_NEON
  linearNeon(input,output,layer.weight.data(),layer.bias.data(),layer.inputs,layer.outputs,relu);
#else
  linearScalar(input,output,layer.weight.data(),layer.bias.data(),layer.inputs,layer.outputs,relu);
#endif
  }

void SmallNet::linearBatch(const float* const* inputs, float* const* outputs, size_t count,
                           const Linear& layer, bool relu) {
  if(layer.inputs==0 || layer.outputs==0 ||
     layer.outputs>std::numeric_limits<size_t>::max()/layer.inputs ||
     layer.weight.size()!=layer.inputs*layer.outputs ||
     layer.bias.size()!=layer.outputs)
    fail("invalid dense layer shape");
  if(count==0)
    return;
  if(!inputs || !outputs)
    fail("invalid dense batch pointers");
  for(size_t i=0; i<count; ++i)
    if(!inputs[i] || !outputs[i])
      fail("invalid dense batch element pointer");

  size_t i = 0;
#if GOTHIC_SMALLNET_X86_GCC_CLANG
  if(hasAvx2Fma()) {
    for(; i+3<count; i+=4)
      linearBatch4Avx2Fma(inputs+i,outputs+i,layer.weight.data(),layer.bias.data(),layer.inputs,layer.outputs,relu);
    for(; i<count; ++i)
      linearAvx2Fma(inputs[i],outputs[i],layer.weight.data(),layer.bias.data(),layer.inputs,layer.outputs,relu);
    return;
    }
  for(; i+3<count; i+=4)
    linearBatch4Sse2(inputs+i,outputs+i,layer.weight.data(),layer.bias.data(),layer.inputs,layer.outputs,relu);
  for(; i<count; ++i)
    linearSse2(inputs[i],outputs[i],layer.weight.data(),layer.bias.data(),layer.inputs,layer.outputs,relu);
#elif GOTHIC_SMALLNET_SSE2
  for(; i+3<count; i+=4)
    linearBatch4Sse2(inputs+i,outputs+i,layer.weight.data(),layer.bias.data(),layer.inputs,layer.outputs,relu);
  for(; i<count; ++i)
    linearSse2(inputs[i],outputs[i],layer.weight.data(),layer.bias.data(),layer.inputs,layer.outputs,relu);
#elif GOTHIC_SMALLNET_NEON
  for(; i+3<count; i+=4)
    linearBatch4Neon(inputs+i,outputs+i,layer.weight.data(),layer.bias.data(),layer.inputs,layer.outputs,relu);
  for(; i<count; ++i)
    linearNeon(inputs[i],outputs[i],layer.weight.data(),layer.bias.data(),layer.inputs,layer.outputs,relu);
#else
  for(; i<count; ++i)
    linearScalar(inputs[i],outputs[i],layer.weight.data(),layer.bias.data(),layer.inputs,layer.outputs,relu);
#endif
  }

void SmallNet::layerNorm(const float* input, float* output, const float* gamma, const float* beta,
                         size_t size, float eps) noexcept {
  if(size==0 || !input || !output || !gamma || !beta)
    return;
  const float invN = 1.f/float(size);
  float s0 = 0.f, s1 = 0.f, s2 = 0.f, s3 = 0.f;
  size_t i = 0;
  for(; i+3<size; i+=4) {
    s0 += input[i+0];
    s1 += input[i+1];
    s2 += input[i+2];
    s3 += input[i+3];
    }
  float sum = (s0+s1)+(s2+s3);
  for(; i<size; ++i)
    sum += input[i];
  const float mean = sum*invN;

  float v0 = 0.f, v1 = 0.f, v2 = 0.f, v3 = 0.f;
  i = 0;
  for(; i+3<size; i+=4) {
    const float d0 = input[i+0]-mean;
    const float d1 = input[i+1]-mean;
    const float d2 = input[i+2]-mean;
    const float d3 = input[i+3]-mean;
    v0 += d0*d0;
    v1 += d1*d1;
    v2 += d2*d2;
    v3 += d3*d3;
    }
  float varSum = (v0+v1)+(v2+v3);
  for(; i<size; ++i) {
    const float d = input[i]-mean;
    varSum += d*d;
    }
  const float invStd = 1.f/std::sqrt(varSum*invN+eps);
  for(size_t k=0; k<size; ++k)
    output[k] = (input[k]-mean)*invStd*gamma[k]+beta[k];
  }

void SmallNet::minGruStep(const float* input, float* hidden, const Linear& gateZ, const Linear& candH,
                          float* scratch2xH) {
  if(!input || !hidden || !scratch2xH || gateZ.outputs==0 ||
     gateZ.outputs!=candH.outputs || gateZ.inputs!=candH.inputs)
    fail("invalid minGRU shape");
  const size_t h = gateZ.outputs;
  float* zLogits = scratch2xH;
  float* hTilde = scratch2xH+h;
  linear(input,zLogits,gateZ,false);
  linear(input,hTilde,candH,false);
  for(size_t i=0; i<h; ++i) {
    const float z = sigmoid(zLogits[i]);
    hidden[i] = (1.0f-z)*hidden[i]+z*hTilde[i];
    }
  }

std::vector<float> SmallNet::linear(const float* input, const Linear& layer, bool relu) {
  if(layer.inputs==0 || layer.outputs==0 || layer.outputs>std::numeric_limits<size_t>::max()/layer.inputs ||
     layer.weight.size()!=layer.inputs*layer.outputs || layer.bias.size()!=layer.outputs)
    fail("invalid dense layer shape");
  std::vector<float> result(layer.outputs);
  linear(input,result.data(),layer,relu);
  return result;
  }

float SmallNet::sigmoid(float value) {
  const float exp = std::exp(-std::abs(value));
  return value>=0 ? 1.f/(1.f+exp) : exp/(1.f+exp);
  }

std::vector<float> SmallNet::gruCell(const float* input, const std::vector<float>& hidden,
                                  const Linear& inputLayer, const Linear& hiddenLayer) {
  const size_t size = hidden.size();
  if(size==0 || size>std::numeric_limits<size_t>::max()/3 || hiddenLayer.inputs!=size ||
     inputLayer.outputs!=3*size || hiddenLayer.outputs!=3*size)
    fail("invalid GRU cell shape");
  const auto inputGates = linear(input,inputLayer);
  const auto hiddenGates = linear(hidden.data(),hiddenLayer);
  std::vector<float> result(size);
  for(size_t i=0; i<size; ++i) {
    const float reset = sigmoid(inputGates[i]+hiddenGates[i]);
    const float update = sigmoid(inputGates[size+i]+hiddenGates[size+i]);
    const float next = std::tanh(inputGates[2*size+i]+reset*hiddenGates[2*size+i]);
    result[i] = next+update*(hidden[i]-next);
    }
  return result;
  }
