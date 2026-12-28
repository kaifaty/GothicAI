#ifndef NIGHT_FOG_GLSL
#define NIGHT_FOG_GLSL

// Advect a periodic field in world metres. A full clock cycle translates it by
// three tiles in X and one in Z, keeping the phase continuous across tick wrap.
float mistDensity(vec3 p, uint tick) {
  vec2 drift = vec2(384.0,128.0)*(float(tick & 2097151u)/2097152.0);
  vec2 q = (p.xz-drift)*(6.2831853/128.0);
  float bank = sin(dot(q,vec2(4,-3)) + p.y*1.1 + sin(q.y*3.0));
  float fold = sin(dot(q,vec2(-10,7)) + p.y*2.7 + 1.8*bank + sin(q.x*7.0));
  float wisp = sin(dot(q,vec2(27,16)) + p.y*4.2 + 1.6*fold);
  return clamp(0.82 + 0.48*bank + 0.52*fold + 0.37*wisp, 0.09, 2.2);
  }

// Shore map stores surface height and horizontal distance in centimetres.
// Filter the contribution, never the height across empty cells or cliffs.
float lowMist(vec3 p, sampler2D shore, vec3 mapInfo) {
  float ground = 1.0-smoothstep(-1.6,1.0,p.y);
  vec2 uv = (p.xz*100.0-mapInfo.xy)*mapInfo.z;
  float border = max(abs(uv.x-0.5),abs(uv.y-0.5));
  if(mapInfo.z==0.0 || border>=0.49)
    return ground;
  vec2 cell = uv*vec2(textureSize(shore,0))-0.5;
  vec2 f = fract(cell);
  float water = 0.0;
  for(int i=0;i<4;++i) {
    ivec2 offset = ivec2(i&1,i>>1);
    vec2 sampleInfo = texelFetch(shore,ivec2(cell)+offset,0).rg;
    vec2 weight = mix(1.0-f,f,vec2(offset));
    float layer = 1.0-smoothstep(0.0,1.9,abs(p.y-0.01*sampleInfo.x));
    water += weight.x*weight.y*layer*(1.0-smoothstep(0.0,370.0,sampleInfo.y));
    }
  return ground + 1.6*water*(1.0-smoothstep(0.38,0.49,border));
  }

float nightMist(vec3 p, uint tick, sampler2D shore, vec3 mapInfo) {
  return mistDensity(p,tick)*(0.87 + 0.55*lowMist(p,shore,mapInfo));
  }

// Evaluate after the solar LUT scale. Moon radiance divided by solar lux would
// lose precision in the half-float volume. Integrate a diffuse source as L*(1-T).
vec3 moonMist(vec2 uv, mat4 invViewProj, float night, float skyVis, float storm, float trans) {
  if(night<=0.0 || trans>=1.0)
    return vec3(0);
  vec4 farPoint = invViewProj*vec4(uv*2.0-1.0,dFogMax,1.0);
  vec4 nearPoint = invViewProj*vec4(uv*2.0-1.0,dFogMin,1.0);
  vec3 ray = normalize(farPoint.xyz/farPoint.w - nearPoint.xyz/nearPoint.w);
  // Same moon as Renderer::drawSunMoon and the cloud pass.
  float forward = max(0.0,dot(ray,normalize(vec3(-1,1,0))));
  float phase = 0.78 + 0.72*forward*forward;
  vec3 flux = GMoonIntensity*vec3(0.146,0.151,0.163);
  return flux*(night*phase*skyVis*(1.0-0.45*storm)*(1.0-trans));
  }
#endif
