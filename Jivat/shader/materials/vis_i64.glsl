// Exact 64-bit signed integer emulation on standard 32-bit GLSL (imulExtended / uaddCarry / usubBorrow)
// for VISBUF_32_* compute software rasterizers without requiring GL_ARB_gpu_shader_int64.
struct VisI64 {
  int  hi;
  uint lo;
  };

VisI64 visI64FromInt(int v) {
  return VisI64(v < 0 ? -1 : 0, uint(v));
  }

VisI64 visI64Mul(int a, int b) {
  int msb, lsb;
  imulExtended(a, b, msb, lsb);
  return VisI64(msb, uint(lsb));
  }

VisI64 visI64Add(VisI64 a, VisI64 b) {
  uint carry;
  uint lo = uaddCarry(a.lo, b.lo, carry);
  return VisI64(a.hi + b.hi + int(carry), lo);
  }

VisI64 visI64Sub(VisI64 a, VisI64 b) {
  uint borrow;
  uint lo = usubBorrow(a.lo, b.lo, borrow);
  return VisI64(a.hi - b.hi - int(borrow), lo);
  }

VisI64 visI64Neg(VisI64 a) {
  return visI64Sub(VisI64(0, 0u), a);
  }

float visI64ToFloat(VisI64 a) {
  if(a.hi < 0) {
    VisI64 n = visI64Neg(a);
    return -(float(n.hi) * 4294967296.0 + float(n.lo));
    }
  return float(a.hi) * 4294967296.0 + float(a.lo);
  }
