(globalThis.TURBOPACK||(globalThis.TURBOPACK=[])).push(["object"==typeof document?document.currentScript:void 0,61131,e=>{"use strict";let t=Math.ceil(255/16),r={colors:["#F6B8D8","#FBEF7C","#C6F5B4","#A8F0F2","#7FB4F9","#A9EEF4","#8CBDF9","#B7F3D0","#FBEE78","#F9C3CF"],shadow:[.48,.5,.98],highlight:[1,1,1],depth:.62,sheen:.55},a={colors:["#B4307E","#C98A1E","#2F9E6B","#1B8FA6","#2F5FE0","#1E93B0","#3A63E6","#2A9C7C","#C78F22","#B8386F"],shadow:[.05,.04,.2],highlight:[.75,.9,1],depth:.8,sheen:.35},o=r.colors.length,i=[-.42,-.62,.66],s=[[-470,160],[-360,175],[-295,115],[-320,5],[-360,-95],[-365,-150],[-325,-175],[-230,-135],[-50,-25],[60,36],[180,56],[290,44],[390,30],[461,59],[490,130],[461,201],[390,230],[319,201],[290,130],[287,40],[291,-60],[315,-140],[372,-195],[460,-205],[560,-150]],n=`
const SAMPLES = 256;
const GROUP = 16;
const GROUPS = ${t};
const STOPS = ${o};
// The shadow of the ribbon on itself: how far it reaches, in radii, on the
// side of the light and on the side away from it, then how dark it gets.
const SHADOW_NEAR = 0.25;
const SHADOW_FAR = 0.9;
const SHADOW_DEPTH = 0.5;
// How many stretches on each side of the turn of the loop are read as one
// ribbon, whatever the strand.
const JOIN = 8;
// How many samples past the turn it takes the ribbon to rise over the layer
// that is in front of it until there: text at the turn fades, it is not cut.
const RISE = 12.0;

struct Uniforms {
  // The width of the ribbon, how many samples of it are drawn so far, where
  // the palette starts, and the size of a pixel of the page.
  ribbon: vec4f,
  // xyz, then how much the shaded side takes of the shadow tint.
  light: vec4f,
  // xyz, then how much the lit side takes of the highlight.
  shadow: vec4f,
  // xyz, then the sample where the loop of the ribbon turns back.
  highlight: vec4f,
  // The palette, in Oklab.
  stops: array<vec4f, STOPS>,
  // A circle around every group of stretches: xy, then its radius.
  groups: array<vec4f, GROUPS>,
  // xy: a point of the spine, at evenly spaced distances. The rest is the
  // stride of an array in a uniform buffer.
  spine: array<vec4f, SAMPLES>,
}

@group(0) @binding(0) var<uniform> u: Uniforms;
// The page, premultiplied: what the whole ribbon passes over, then what stays
// in front of the ribbon until it loops.
@group(0) @binding(1) var under: texture_2d<f32>;
@group(0) @binding(2) var over: texture_2d<f32>;

const LAB_TO_LMS = mat3x3f(
  1.0, 1.0, 1.0,
  0.3963377774, -0.1055613458, -0.0894841775,
  0.2158037573, -0.0638541728, -1.2914855480
);
const LMS_TO_RGB = mat3x3f(
  4.0767416621, -1.2684380046, -0.0041960863,
  -3.3077115913, 2.6097574011, -0.7034186147,
  0.2309699292, -0.3413193965, 1.7076147010
);

fn oklabToSrgb(lab: vec3f) -> vec3f {
  let lms = LAB_TO_LMS * lab;
  let rgb = saturate(LMS_TO_RGB * (lms * lms * lms));
  return mix(
    12.92 * rgb,
    1.055 * pow(rgb, vec3f(1.0 / 2.4)) - 0.055,
    step(vec3f(0.0031308), rgb)
  );
}

// The stops are evenly spaced on a cycle: the last one blends back into the
// first, and each one weighs by how close it is to t.
fn pigment(t: f32) -> vec3f {
  let x = fract(t) * f32(STOPS);
  var lab = vec3f(0.0);
  for (var i = 0; i < STOPS; i++) {
    let gap = abs(x - f32(i));
    lab += u.stops[i].xyz * max(1.0 - min(gap, f32(STOPS) - gap), 0.0);
  }
  return oklabToSrgb(lab);
}

// One triangle that covers the canvas.
@vertex
fn vs(@builtin(vertex_index) index: u32) -> @builtin(position) vec4f {
  let corners = array(vec2f(-1.0, -1.0), vec2f(3.0, -1.0), vec2f(-1.0, 3.0));
  return vec4f(corners[index], 0.0, 1.0);
}

// The ribbon read as a round tube: the normal faces the viewer on the spine
// and leans away from it toward the edges. The side turned away from the
// light slides toward the shadow tint, the side facing it lifts toward the
// highlight.
fn pearl(side: vec2f, t: f32) -> vec3f {
  let across = side / max(length(side), 1.0);
  let normal = vec3f(across, sqrt(max(1.0 - dot(across, across), 0.0)));
  let facing = dot(normal, normalize(u.light.xyz));
  var color = pigment(t / f32(SAMPLES - 1) + u.ribbon.z);
  color = mix(mix(color, u.shadow.xyz, u.light.w), color, smoothstep(-0.8, 0.7, facing));
  return mix(color, u.highlight.xyz, pow(max(facing, 0.0), 2.5) * u.shadow.w);
}

@fragment
fn fs(@builtin(position) position: vec4f) -> @location(0) vec4f {
  let p = position.xy;
  let below = textureLoad(under, vec2i(p), 0);
  let above = textureLoad(over, vec2i(p), 0);
  let radius = 0.5 * u.ribbon.x;
  let end = u.ribbon.y;
  let pixel = u.ribbon.w;
  let turn = u.highlight.w;

  // The ribbon is the union of the capsules around the stretches of its
  // spine: p is in it if one of them has a point within its radius of p.
  // That holds whatever the bend, even one tighter than the ribbon is wide.
  //
  // Where two stretches meet, as inside a fold, each says something else of
  // p: where it is across the ribbon, and how far along. Every stretch
  // weighs in by how deep p is under its surface, so that one takes over
  // from the other within a few pixels instead of at a line.
  //
  // Where the ribbon crosses itself, nothing is to be blended: one strand is
  // over the other. So there are two accounts of p: one by the stretches
  // before the turn of the loop, one by those after it. Around the turn the
  // two strands are one ribbon, and its stretches weigh in both accounts.
  let blend = 0.08 * radius;
  // How far p is from the surface of a strand: negative inside.
  var nearest = array(1e9, 1e9);
  var weight = array(0.0, 0.0);
  // Where p is across a strand: zero on the spine, one at the edge.
  var across = array(vec2f(0.0), vec2f(0.0));
  // How far p is along the path, in samples.
  var along = array(0.0, 0.0);
  // A stretch matters to p as far as its shadow reaches.
  let range = SHADOW_FAR * radius + 2.0 * pixel;
  let last = i32(ceil(end));
  // The first stretch after the turn. The strand that starts there has no
  // round end: it is cut straight across, where the other one stops.
  let after = i32(floor(turn)) + 1;
  let cut = u.spine[after - 1].xy;
  let behind = dot(p - cut, u.spine[after].xy - cut) < 0.0;
  for (var g = 0; g < GROUPS; g++) {
    let first = g * GROUP + 1;
    if (first > last) {
      break;
    }
    let around = u.groups[g];
    if (distance(p, around.xy) > around.z + radius + range) {
      continue;
    }
    let stop = min(first + GROUP, min(last + 1, SAMPLES));
    for (var i = first; i < stop; i++) {
      let a = u.spine[i - 1].xy;
      let ab = u.spine[i].xy - a;
      // How much of this stretch is drawn: all of it, except the last one,
      // whose end is the round tip of the ribbon.
      let reach = min(end - f32(i - 1), 1.0);
      let h = clamp(dot(p - a, ab) / dot(ab, ab), 0.0, reach);
      let c = a + h * ab;
      let d = distance(p, c) - radius;
      if (d > range) {
        continue;
      }
      if (i < after) {
        nearest[0] = min(nearest[0], d);
      } else if (i >= after + JOIN || !behind) {
        nearest[1] = min(nearest[1], d);
      }
      let w = exp(-d / blend);
      if (i < after + JOIN) {
        weight[0] += w;
        across[0] += w * (p - c) / radius;
        along[0] += w * (f32(i - 1) + h);
      }
      if (i >= after - JOIN) {
        weight[1] += w;
        across[1] += w * (p - c) / radius;
        along[1] += w * (f32(i - 1) + h);
      }
    }
  }

  // How much of the pixel each strand covers. Premultiplied from here on.
  let lower = saturate(0.5 - nearest[0] / pixel);
  let upper = saturate(0.5 - nearest[1] / pixel);
  var ribbon = vec4f(0.0);
  if (lower > 0.0 && upper < 1.0) {
    let t = along[0] / weight[0];
    var color = pearl(across[0] / weight[0], t);
    if (weight[1] > 0.0) {
      // The strand that passes over this one casts a soft shadow on it,
      // which reaches further on the side away from the light. There is
      // none near the turn, where the two strands are one ribbon.
      let outward = across[1] / weight[1];
      let lee = 0.5 - 0.5 * dot(outward / max(length(outward), 1e-4), normalize(u.light.xy));
      let reach = mix(SHADOW_NEAR, SHADOW_FAR, lee) * radius;
      let shade = (1.0 - smoothstep(0.0, reach, nearest[1])) * smoothstep(0.0, 12.0, turn - t);
      color = mix(color, color * u.shadow.xyz, SHADOW_DEPTH * shade);
    }
    ribbon = vec4f(color, 1.0) * lower;
  }
  // The lower strand over one layer.
  let base = ribbon + below * (1.0 - ribbon.a);
  if (upper <= 0.0) {
    return above + base * (1.0 - above.a);
  }
  // The other layer goes over the upper strand where it leaves the turn, as
  // it does over the lower one, and under it further on. Both orders give the
  // same pixel where that layer is empty: the two strands join without a seam.
  let t = along[1] / weight[1];
  let strand = vec4f(pearl(across[1] / weight[1], t), 1.0) * upper;
  let front = above + (strand + base * (1.0 - upper)) * (1.0 - above.a);
  let back = strand + (above + base * (1.0 - above.a)) * (1.0 - upper);
  return mix(front, back, smoothstep(0.0, RISE, t - turn));
}
`,h=e=>e<=.04045?e/12.92:Math.pow((e+.055)/1.055,2.4),l=Math.cbrt(.0425),c=12*l*l*400/1088,f=async()=>{let e=await navigator.gpu?.requestAdapter();if(!e)throw Error("WebGPU is not available.");let t=await e.requestDevice(),r=navigator.gpu.getPreferredCanvasFormat(),a=t.createShaderModule({code:n}),o=t.createRenderPipeline({layout:"auto",vertex:{module:a},fragment:{module:a,targets:[{format:r}]}});return{device:t,format:r,pipeline:o}},d=null,u=async(e,n,u)=>{d??=f().catch(e=>{throw d=null,e});let{device:p,format:b,pipeline:g}=await d,w=e.getContext("webgpu");w.configure({device:p,format:b,alphaMode:"premultiplied"});let m=new Float32Array((4+o+t+256)*4),v=(4+o)*4,x=v+4*t,y=p.createBuffer({size:m.byteLength,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST}),T=n,M=[],S=null,A=[],O=1,P=performance.now(),E=0,F=!0,B=0,R=!0,U=()=>{let r=T.still?0:performance.now()-P,a=T.still?1:(e=>{let t;if(e<400){let t=e/400;return .17*(c*t+(1-c)*(1-Math.pow(1-t,3)))}return(t=Math.min(l+(e-400)/6400,1))<.5?4*t*t*t:1-Math.pow(-2*t+2,3)/2})(r);(r=>{let a=e.width/2,o=e.height/2,i=T.still?A:A.map(([e,t])=>{let i,s,[n,h]=[14*Math.sin(2*Math.PI*r/11e3+.004*(i=(e-a)/O)+.003*(s=(t-o)/O)),14*Math.cos(2*Math.PI*r/8e3+.003*i-.005*s)];return[e+n*O,t+h*O]});m[15]=((e,t,r)=>{let a=(e.length-3)*16+1,o=new Float32Array(2*a),i=new Float32Array(a);for(let t=0;t<a;t++){let r=Math.min(Math.floor(t/16),e.length-4),[a,s,n,h]=e.slice(r,r+4),l=t/16-r,c=1-l;for(let e=0;e<2;e++){let r=s[e]+(n[e]-a[e])/6,i=n[e]-(h[e]-s[e])/6;o[2*t+e]=c*c*c*s[e]+3*c*c*l*r+3*c*l*l*i+l*l*l*n[e]}t>0&&(i[t]=i[t-1]+Math.hypot(o[2*t]-o[2*t-2],o[2*t+1]-o[2*t-1]))}let s=i[a-1],n=0;for(let e=0;e<256;e++){let h=e/255*s;for(;n<a-2&&i[n+1]<h;)n++;let l=(h-i[n])/(i[n+1]-i[n]||1);t[r+4*e]=o[2*n]+l*(o[2*n+2]-o[2*n]),t[r+4*e+1]=o[2*n+1]+l*(o[2*n+3]-o[2*n+1])}return i[272]/s*255})(i,m,x);for(let e=0;e<t;e++){let t=x+16*e*4,r=x+4*Math.min((e+1)*16,255),a=1/0,o=1/0,i=-1/0,s=-1/0;for(let e=t;e<=r;e+=4)a=Math.min(a,m[e]),i=Math.max(i,m[e]),o=Math.min(o,m[e+1]),s=Math.max(s,m[e+1]);let n=(a+i)/2,h=(o+s)/2,l=0;for(let e=t;e<=r;e+=4)l=Math.max(l,Math.hypot(m[e]-n,m[e+1]-h));m.set([n,h,l],v+4*e)}})(r),m[1]=255*a,m[2]=r/48e3,p.queue.writeBuffer(y,0,m);let o=p.createCommandEncoder(),i=o.beginRenderPass({colorAttachments:[{view:w.getCurrentTexture().createView(),loadOp:"clear",storeOp:"store",clearValue:[0,0,0,0]}]});return i.setPipeline(g),i.setBindGroup(0,S),i.draw(3),i.end(),p.queue.submit([o.finish()]),a<1},_=()=>{if(!R)return;let e=performance.now();(F||e-E>=30)&&(F=U(),E=e),T.still||(B=requestAnimationFrame(_))},C=()=>{R&&u&&2===M.length&&u(p.queue,M[0],M[1])},G=t=>{var o;let n,l,c,f,d,u,b,w,v;T=t;let x=Math.max(1,Math.round(t.width*t.pixelRatio)),P=Math.max(1,Math.round(t.height*t.pixelRatio));e.width===x&&e.height===P&&S||(e.width=x,e.height=P,M.forEach(e=>e.destroy()),M=[0,1].map(()=>p.createTexture({size:[x,P],format:"rgba8unorm",usage:GPUTextureUsage.COPY_DST|GPUTextureUsage.TEXTURE_BINDING|GPUTextureUsage.RENDER_ATTACHMENT})),S=p.createBindGroup({layout:g.getBindGroupLayout(0),entries:[{binding:0,resource:{buffer:y}},{binding:1,resource:M[0].createView()},{binding:2,resource:M[1].createView()}]})),C(),O=Math.min(P/620,x/1040),n=T.dark?a:r,m.set([90*O,0,0,T.pixelRatio],0),m.set([...i,n.depth],4),m.set([...n.shadow,n.sheen],8),m.set([...n.highlight,0],12),n.colors.forEach((e,t)=>{m.set((e=>{let[t,r,a]=[1,3,5].map(t=>parseInt(e.slice(t,t+2),16)/255).map(h),o=Math.cbrt(.4122214708*t+.5363325363*r+.0514459929*a),i=Math.cbrt(.2119034982*t+.6806995451*r+.1073969566*a),s=Math.cbrt(.0883024619*t+.2817188376*r+.6299787005*a);return[.2104542553*o+.793617785*i-.0040720468*s,1.9779984951*o-2.428592205*i+.4505937099*s,.0259040371*o+.7827717662*i-.808675766*s]})(e),16+4*t)}),o=O,l=x/2,c=P/2,f=90*o,d=260*o,u=l+s[0][0]*o,b=l+s[s.length-1][0]*o,w=Math.min(-f,u-d),v=Math.max(x+f,b+d),A=[[w-420*o,c-150*o],[w,c-40*o],[(w+u)/2,c+85*o],...s.map(([e,t])=>[l+e*o,c+t*o]),[(v+b)/2,c-55*o],[v,c+60*o],[v+420*o,c+190*o]],cancelAnimationFrame(B),F=!0,_()};return P=performance.now(),G(n),{update:G,paint:()=>{C(),T.still&&U()},destroy:()=>{R=!1,cancelAnimationFrame(B),M.forEach(e=>e.destroy()),y.destroy()}}};e.s(["mountRibbon",0,u])}]);