(globalThis.TURBOPACK||(globalThis.TURBOPACK=[])).push(["object"==typeof document?document.currentScript:void 0,61131,e=>{"use strict";var t=e.i(24438);let a=t.$/2,r=[[0,"#40CFC6"],[.1,"#3DBCE6"],[.19,"#6191E6"],[.29,"#9A60E0"],[.43,"#D9569F"],[.54,"#FF6461"],[.62,"#FF9B5C"],[.7,"#FCC95A"],[.78,"#B3E36B"],[.9,"#46DD88"],[1,"#40CFC6"]],n=r.length,o=58*Math.PI/180,s=.32,i=.22,h=`
const STOPS = ${n};
// The light, from the top left and leaning toward the viewer.
const LIGHT = vec3f(-0.42, -0.62, 0.66);
// A pass of the ribbon starts to shade another one this far along the path
// from it, and fully from four times as far: closer, it is the same pass
// bending.
const SELF = ${3*a}.0;

struct Uniforms {
  // How far the glass has settled into the flat logo.
  flatten: f32,
  pad0: f32,
  // The last segment drawn so far, and how much of it.
  endSegment: u32,
  endT: f32,
  // How much of the page the shadow darkens, where the segments of the
  // shadow start in the buffer, and whether there is one.
  shadow: f32,
  count: u32,
  lifted: f32,
  pad1: f32,
  // The hues in Oklab, then where each one is along the path.
  stops: array<vec4f, STOPS>,
}
@group(0) @binding(0) var<uniform> u: Uniforms;

// In pixels of the canvas.
struct Segment {
  p1: vec2f,
  cp: vec2f,
  p2: vec2f,
  lo: vec2f,
  hi: vec2f,
  arc: vec2f,
  hue: vec2f,
  radius: vec2f,
  speed: f32,
  start: f32,
  soft: f32,
  dark: f32,
}
@group(0) @binding(1) var<storage, read> segments: array<Segment>;

// One triangle that covers the canvas.
@vertex
fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  let p = vec2f(f32((i << 1u) & 2u), f32(i & 2u));
  return vec4f(p * 2.0 - 1.0, 0.0, 1.0);
}

fn bezier(s: Segment, t: f32) -> vec2f {
  let m = 1.0 - t;
  return m * m * s.p1 + 2.0 * m * t * s.cp + t * t * s.p2;
}

fn tangentAt(s: Segment, t: f32) -> vec2f {
  let d = 2.0 * (1.0 - t) * (s.cp - s.p1) + 2.0 * t * (s.p2 - s.cp);
  let l = length(d);
  return select(vec2f(1.0, 0.0), d / l, l > 1e-6);
}

fn radiusAt(s: Segment, t: f32) -> f32 {
  return mix(s.radius.x, s.radius.y, t);
}

// The round nib at t, as a distance from p: negative inside.
fn valueAt(s: Segment, t: f32, p: vec2f) -> f32 {
  return distance(p, bezier(s, t)) - radiusAt(s, t);
}

struct Hit {
  covered: bool,
  t: f32,
  fmin: f32,
}

// The last stamp of a segment, from start back to 0, that covers p: the
// march steps back by as much as the nib can move, or grow, without
// reaching p. It goes on until p is deep enough under the nib for its edge,
// as soft as the segment says.
fn sweepSegment(s: Segment, p: vec2f, start: f32) -> Hit {
  let owner = 0.5;
  let slack = 0.125;
  let enough = 0.5 - max(s.soft, 1.0);
  let invL = 1.0 / max(s.speed + abs(s.radius.y - s.radius.x), 1e-4);
  var hit = Hit(false, 0.0, 1e9);
  var t = start;
  var above = start;
  for (var k = 0u; k < 2048u; k++) {
    let v = valueAt(s, t, p);
    hit.fmin = min(hit.fmin, v);
    if (!hit.covered && v <= owner) {
      hit.covered = true;
      hit.t = start;
      if (t < start) {
        var lo = t;
        var hi = above;
        for (var it = 0; it < 14; it++) {
          let mid = 0.5 * (lo + hi);
          if (valueAt(s, mid, p) <= owner) {
            lo = mid;
          } else {
            hi = mid;
          }
        }
        hit.t = lo;
      }
    }
    if ((hit.covered && hit.fmin <= enough) || t <= 0.0) {
      break;
    }
    above = t;
    let level = min(hit.fmin, owner) - slack;
    t = max(t - (v - level) * invL, 0.0);
  }
  return hit;
}

struct Owner {
  covered: bool,
  // In the buffer.
  segment: u32,
  t: f32,
  fmin: f32,
  // How far along the path the owner is.
  arc: f32,
}

struct Owners {
  top: Owner,
  under: Owner,
}

fn noOwner() -> Owner {
  return Owner(false, 0u, 0.0, 1e9, 0.0);
}

// The segments from base in path order: the last chain of them that covers
// the pixel is on top, the chain before it is under it.
fn sweep(p: vec2f, base: u32) -> Owners {
  var top = noOwner();
  var under = noOwner();
  var prevWithin = false;
  var chainMin = 1e9;
  var inChain = false;
  for (var i = 0u; i <= u.endSegment; i++) {
    let s = segments[base + i];
    var within = false;
    if (all(p >= s.lo) && all(p <= s.hi)) {
      let h = sweepSegment(s, p, select(1.0, u.endT, i == u.endSegment));
      within = h.fmin <= max(s.soft, 1.0);
      if (!(within && prevWithin)) {
        chainMin = 1e9;
        inChain = false;
      }
      chainMin = min(chainMin, h.fmin);
      if (inChain) {
        top.fmin = chainMin;
      }
      if (h.covered) {
        if (!inChain) {
          under = top;
        }
        top = Owner(true, base + i, h.t, chainMin, mix(s.arc.x, s.arc.y, h.t));
        inChain = true;
      }
    } else {
      inChain = false;
    }
    prevWithin = within;
  }
  return Owners(top, under);
}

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

// The hue at h along the path, blended in Oklab between the stops around
// it, in linear sRGB. The last stop is the first one again.
fn pigment(h: f32) -> vec3f {
  let x = fract(h);
  var lab = u.stops[0].xyz;
  for (var i = 1; i < STOPS; i++) {
    let a = u.stops[i - 1];
    let b = u.stops[i];
    if (x >= a.w && x <= b.w) {
      lab = mix(a.xyz, b.xyz, (x - a.w) / max(b.w - a.w, 1e-4));
    }
  }
  let lms = LAB_TO_LMS * lab;
  return saturate(LMS_TO_RGB * (lms * lms * lms));
}

// Highlights roll off into white instead of clipping each channel.
fn shoulder(c: vec3f) -> vec3f {
  let knee = 0.8;
  let over = max(c - vec3f(knee), vec3f(0.0));
  let rolled = vec3f(knee) + (1.0 - knee) * (vec3f(1.0) - exp(-over / (1.0 - knee)));
  let soft = select(rolled, c, c <= vec3f(knee));
  // What a channel cannot hold spills into the others: bright hues whiten.
  let spill = max(max(c.r, c.g), c.b) - max(max(soft.r, soft.g), soft.b);
  return min(soft + vec3f(0.6 * max(spill, 0.0)), vec3f(1.0));
}

fn encode(rgb: vec3f) -> vec3f {
  let c = saturate(rgb);
  return mix(
    12.92 * c,
    1.055 * pow(c, vec3f(1.0 / 2.4)) - 0.055,
    step(vec3f(0.0031308), c)
  );
}

// Where p is across the ribbon, from the spine, in radii. The owner is the
// last stamp over p, which p is at the back of: what is behind it is inside
// the ribbon, except before the first stamp of a stroke, in its round cap.
fn across(o: Owner, p: vec2f) -> vec2f {
  let s = segments[o.segment];
  let q = p - bezier(s, o.t);
  let tangent = tangentAt(s, o.t);
  var side = q - tangent * min(dot(q, tangent), 0.0);
  if (s.start > 0.5 && dot(p - s.p1, tangentAt(s, 0.0)) < 0.0) {
    side = p - s.p1;
  }
  return side / radiusAt(s, o.t);
}

// The ribbon as a tube of colored glass, settling into the flat colors of
// the logo. Linear light.
fn shade(o: Owner, p: vec2f) -> vec3f {
  let s = segments[o.segment];
  var side = across(o, p);
  side /= max(length(side), 1.0);
  let tangent = tangentAt(s, o.t);
  let lean = dot(side, vec2f(-tangent.y, tangent.x));
  let gloss = 1.0 - u.flatten;

  // The hue along the path, leaning toward the next one on one side of the
  // ribbon and the previous one on the other, as a gradient of the logo
  // would across a stroke.
  let hue = mix(s.hue.x, s.hue.y, o.t) + 0.025 * lean * gloss;
  let color = pigment(hue);
  if (gloss <= 0.0) {
    return color;
  }

  // The tube as the camera sees it: its normal faces the eye on the spine
  // and leans away toward the edges, whichever way the tube runs.
  let normal = vec3f(side, sqrt(max(1.0 - dot(side, side), 0.0)));
  // How thick the tube is in front of p: one on the spine, none at the edge.
  let thick = normal.z;

  // Light through the glass: the further it goes, the deeper the color.
  let body = pow(max(color, vec3f(1e-3)), vec3f(mix(0.45, 1.35, thick)));
  let light = normalize(LIGHT);
  let halfway = normalize(light + vec3f(0.0, 0.0, 1.0));
  let facing = dot(normal, light);
  // Light wraps around the tube: glass is never dark on its far side.
  let diffuse = saturate((facing + 0.6) / 1.6);
  var lit = body * (0.55 + 0.6 * diffuse);
  // A sharp highlight on the glass, and a broad sheen.
  let h = max(dot(normal, halfway), 0.0);
  lit += vec3f(0.55 * pow(h, 60.0) + 0.08 * pow(h, 6.0));
  // At grazing angles the rim takes the hue that follows, pearly.
  let rim = pow(1.0 - thick, 3.0);
  lit = mix(lit, pigment(hue + 0.08) * 1.15, 0.45 * rim);
  return mix(color, shoulder(lit), gloss);
}

fn coverage(o: Owner) -> f32 {
  return select(0.0, saturate(0.5 - o.fmin), o.covered);
}

// The shadow is softer the higher the tube: its nib is wider by half its
// softness, which fades in over the whole of it.
fn shadowCoverage(o: Owner) -> f32 {
  let s = segments[o.segment];
  let soft = max(s.soft, 1.0);
  let cover = saturate((0.5 - o.fmin) / soft) * s.dark;
  return select(0.0, cover, o.covered);
}

// How much of the shadow of a caster falls on an owner: only from further
// along the path, fading in with how far, so that where the path bends
// back on itself, as in the loop of the k, its edge is soft.
fn selfShadow(o: Owner, caster: Owner) -> f32 {
  if (!caster.covered) {
    return 0.0;
  }
  return shadowCoverage(caster) * smoothstep(SELF, 4.0 * SELF, caster.arc - o.arc);
}

@fragment
fn fs(@builtin(position) position: vec4f) -> @location(0) vec4f {
  let p = position.xy;
  let owners = sweep(p, 0u);
  var dropped = 0.0;
  var casters = Owners(noOwner(), noOwner());
  if (u.lifted > 0.0) {
    casters = sweep(p, u.count);
    dropped = max(shadowCoverage(casters.top), shadowCoverage(casters.under));
  }

  // On the page, premultiplied: the shadow, then the ribbon over it.
  var color = vec4f(0.0, 0.0, 0.0, u.shadow * dropped);
  if (owners.under.covered) {
    let deep = mix(1.0, 0.72, 1.0 - u.flatten);
    let ink = vec4f(shade(owners.under, p) * deep, 1.0);
    color = mix(color, ink, coverage(owners.under));
  }
  if (owners.top.covered) {
    var ink = shade(owners.top, p);
    // What comes later along the path is above: its shadow falls on this.
    ink *= 1.0 - 0.3 * max(
      selfShadow(owners.top, casters.top),
      selfShadow(owners.top, casters.under)
    );
    color = mix(color, vec4f(ink, 1.0), coverage(owners.top));
  }
  return vec4f(encode(color.rgb / max(color.a, 1e-4)) * color.a, color.a);
}
`,l=e=>e<=.04045?e/12.92:Math.pow((e+.055)/1.055,2.4),f=e=>Math.min(Math.max(e,0),1),c=e=>(1-Math.cos(Math.PI*e))/2,d=(e,t,a)=>{let r=f((a-e)/(t-e));return r*r*(3-2*r)},u=(e,t,a)=>[e[0]+(t[0]-e[0])*a,e[1]+(t[1]-e[1])*a],p=([e,t,a,r])=>{let n=[],o=[e,t,a,r];for(let e=4;e>0;e--){let t=1/e,[a,r,s,i]=o,h=u(a,r,t),l=u(r,s,t),f=u(s,i,t),c=u(h,l,t),d=u(l,f,t),p=u(c,d,t);n.push([a,[(3*(h[0]+c[0])-a[0]-p[0])/4,(3*(h[1]+c[1])-a[1]-p[1])/4],p]),o=[p,d,f,i]}return n},m=([e,t,a])=>{let r=0,n=e;for(let o=1;o<=16;o++){let s=o/16,i=u(u(e,t,s),u(t,a,s),s);r+=Math.hypot(i[0]-n[0],i[1]-n[1]),n=i}return r},g=(()=>{let e=t.Q.map(e=>(e=>{let t=e.match(/[MC]|-?(?:\d+\.?\d*|\.\d+)(?:e[-+]?\d+)?/gi)??[],a=[],r=0,n="",o=[0,0],s=()=>[parseFloat(t[r++]),parseFloat(t[r++])];for(;r<t.length;)if(/^[MC]$/i.test(t[r])&&(n=t[r++]),"M"===n)o=s(),n="";else if("C"===n){let e=s(),t=s(),r=s();a.push([o,e,t,r]),o=r}else throw Error(`Unexpected path data at ${t[r]}.`);return a})(e).map(p)),a=e.flat(2).reduce((e,t)=>e+m(t),0),r=0,n=0,o=1/0;for(let s of e.flat(2)){let e=Math.hypot(s[0][0]-t.R.x,s[0][1]-t.R.y);e<o&&(o=e,n=r/a),r+=m(s)}let s=[],i=0,h=0;return e.forEach(e=>{e.forEach((e,r)=>{let o,l;e.forEach((e,t)=>{let n=m(e);s.push({quad:e,arc:[i,i+n],hue:[h,h+n/a],start:0===r&&0===t}),i+=n,h+=n/a}),o=e[3][2],l=[t.R.after.x,t.R.after.y],1>Math.hypot(o[0]-l[0],o[1]-l[1])&&(()=>{let e=[],a=1.5/Math.cos(Math.PI/8),r=(e,a)=>[t.R.x+a*Math.cos(e),t.R.y+a*Math.sin(e)];for(let t=0;t<8;t++){let n=-Math.PI/2+2*Math.PI*t/8,o=n+2*Math.PI/8;e.push([r(n,1.5),r((n+o)/2,a),r(o,1.5)])}return e})().forEach((e,t)=>{s.push({quad:e,arc:[i,i+6.25],hue:[n,n],start:0===t}),i+=6.25})})}),{pieces:s,ends:s.map(e=>e.arc[1]),total:i}})(),v=g.pieces.length,w=async()=>{let e=await navigator.gpu?.requestAdapter();if(!e)throw Error("WebGPU is not available.");let t=await e.requestDevice(),a=navigator.gpu.getPreferredCanvasFormat(),r=t.createShaderModule({code:h}),n=await t.createRenderPipelineAsync({layout:"auto",vertex:{module:r},fragment:{module:r,targets:[{format:a}]}});return{device:t,format:a,pipeline:n}},b=null,x=async e=>{b??=w().catch(e=>{throw b=null,e});let{device:o,format:s,pipeline:i}=await b,h=e.getContext("webgpu");h.configure({device:o,format:s,alphaMode:"premultiplied"});let c=new ArrayBuffer((8+4*n)*4),d=new Float32Array(c),u=new Uint32Array(c),p=o.createBuffer({size:c.byteLength,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST}),m=new Float32Array(2*v*20),x=o.createBuffer({size:m.byteLength,usage:GPUBufferUsage.STORAGE|GPUBufferUsage.COPY_DST}),y=o.createBindGroup({layout:i.getBindGroupLayout(0),entries:[{binding:0,resource:{buffer:p}},{binding:1,resource:{buffer:x}}]});r.forEach(([e,t],a)=>{d.set([...(e=>{let[t,a,r]=[1,3,5].map(t=>parseInt(e.slice(t,t+2),16)/255).map(l),n=Math.cbrt(.4122214708*t+.5363325363*a+.0514459929*r),o=Math.cbrt(.2119034982*t+.6806995451*a+.1073969566*r),s=Math.cbrt(.0883024619*t+.2817188376*a+.6299787005*r);return[.2104542553*n+.793617785*o-.0040720468*s,1.9779984951*n-2.428592205*o+.4505937099*s,.0259040371*n+.7827717662*o-.808675766*s]})(t),e],8+4*a)}),u[5]=v;let M={width:1,height:1},k=a=>{let r=Math.min(M.width/t.v.width,M.height/t.v.height),n=[t.v.x+t.v.width/2,t.v.y+t.v.height/2],o=[e.width/2,e.height/2],s=1.5*M.width,[i,h]=[Math.cos(a),Math.sin(a)];return([e,t],a=0)=>{let l=(e-n[0])*r,f=(t-n[1])*r,c=a*r,d=s/Math.max(s-(f*h+c*i),1);return{at:[o[0]+l*d,o[1]+(f*i-c*h)*d],k:d*r}}};return{camera:k,place:(e,t,r)=>{let n=k(e),o=1+.9*t*n([0,0]).k;g.pieces.forEach((e,s)=>{let i=e.quad.map(e=>n(e,t)),h=e.quad.map(([e,a])=>n([e+.35*t,a+.6*t])),l=(t,n,o,s)=>{let[i,h,l]=n.map(({at:e})=>e),f=a*n[0].k+o,c=a*n[2].k+o,d=Math.max(f,c)+s+1;m.set([...i,...h,...l,Math.min(i[0],h[0],l[0])-d,Math.min(i[1],h[1],l[1])-d,Math.max(i[0],h[0],l[0])+d,Math.max(i[1],h[1],l[1])+d,...e.arc,...e.hue,f,c,2*Math.max(Math.hypot(h[0]-i[0],h[1]-i[1]),Math.hypot(l[0]-h[0],l[1]-h[1])),+!!e.start,s,r],20*t)};l(s,i,0,1),l(v+s,h,o/2,o)})},draw:({tip:e,flatten:t,lifted:a,shadow:r})=>{d[0]=t,d[6]=+!!a,d[4]=r;let n=g.ends.findIndex(t=>t>=e),s=(n=n<0?v-1:n)>0?g.ends[n-1]:0;u[2]=n,d[3]=f((e-s)/(g.ends[n]-s)),o.queue.writeBuffer(p,0,c),o.queue.writeBuffer(x,0,m);let l=o.createCommandEncoder(),w=l.beginRenderPass({colorAttachments:[{view:h.getCurrentTexture().createView(),loadOp:"clear",storeOp:"store",clearValue:[0,0,0,0]}]});e>0&&(w.setPipeline(i),w.setBindGroup(0,y),w.draw(3)),w.end(),o.queue.submit([l.finish()])},fit:e=>{M=e},destroy:()=>{p.destroy(),x.destroy()}}},y=async(e,a,r)=>{let n=await x(e),h=a.getContext("2d"),l=r,u=performance.now(),p=0,m=!0,v={width:1,height:1},w=()=>{var e,r;let b,x,y,M;m&&(b=f((r=e=l.still?1/0:performance.now()-u)/3e3),y=c(Math.pow(x=f(r/4800),1.2)),M={tip:g.total*c(b),tilt:o*(1-y),hover:14*(1-y),flatten:c(f((x-.625)/.375)),done:r>=4800},n.place(M.tilt,M.hover,1-M.flatten),n.draw({tip:M.tip,flatten:M.flatten,lifted:M.hover>0&&M.flatten<1,shadow:l.dark?.45:.16}),((e,r)=>{let{width:o,height:f}=a;h.setTransform(1,0,0,1,0,0),h.clearRect(0,0,o,f);let c=n.camera(e),u=Math.min(v.width/t.v.width,v.height/t.v.height),p=t.v.width/18,m=3*l.pixelRatio/u,g={x:t.v.width*(1+2*t.H.x)/2,y:t.v.height*(1+2*t.H.y)/2},w=t.v.x+t.v.width/2,b=t.v.y+t.v.height/2,x=(l.dark?i:s)*d(0,600,r);h.lineWidth=l.pixelRatio,h.strokeStyle=l.dark?"#ffffff":"#000000";let y=Math.ceil(g.x/p),M=Math.ceil(g.y/p);for(let e=-y;e<=y;e++)for(let t=-M;t<=M;t++){let a=w+e*p,r=b+t*p,n=x*(1-d(.3,.8,Math.hypot((a-w)/g.x,(r-b)/g.y)));n<=.005||(h.globalAlpha=n,h.beginPath(),h.moveTo(...c([a-m,r-m]).at),h.lineTo(...c([a+m,r+m]).at),h.moveTo(...c([a+m,r-m]).at),h.lineTo(...c([a-m,r+m]).at),h.stroke())}h.globalAlpha=1})(M.tilt,e),M.done||(p=requestAnimationFrame(w)))},b=r=>{l=r,v={width:r.width*r.pixelRatio,height:r.height*r.pixelRatio},n.fit(v);let o=Math.max(1,Math.round(v.width*(1+2*t.H.x))),s=Math.max(1,Math.round(v.height*(1+2*t.H.y)));for(let t of[e,a])t.width=o,t.height=s;cancelAnimationFrame(p),w()};return b(r),{update:b,destroy:()=>{m=!1,cancelAnimationFrame(p),n.destroy()}}};e.s(["mountRibbon",0,y])}]);