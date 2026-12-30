vec4 shade(vec3 normal,vec2 uv,vec4 color,float shadow) {
  vec3 n=normal*inversesqrt(max(dot(normal,normal),1e-14));
  vec3 l=normalize(vec3(.64,.42,-.75));
  float pattern=.9+.1*sin(uv.x*38)*sin(uv.y*38);
  vec3 albedo=mix(vec3(.74,.52,.33),color.rgb,.38)*pattern;
  float spec=pow(max(dot(n,normalize(l-vec3(0,0,1))),0.0),48);
  return vec4(albedo*(.3+.64*shadow*max(0.0,dot(n,l)))+.21*spec*shadow,1);
}
