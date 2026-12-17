"use strict";
// The two drawing exports in the sample jobs use literal TJ strings and
// a subset CID font respectively. Unknown layouts stay manual.
function drawingNotes(content) {
    const words = [];
    for (const token of content.matchAll(/\[([^\[\]]{1,4096})\]\s*TJ/g)) {
        let text = "";
        for (const chunk of token[1].matchAll(/\(((?:\\.|[^\\()])*)\)|<([\da-fA-F]+)>/g)) {
            if (chunk[1] !== undefined) {
                text += chunk[1].replace(/\\([0-7]{1,3})/g, (_,n)=>String.fromCharCode(parseInt(n,8)))
                                .replace(/\\([\\()])/g,"$1");
            } else {
                for (let i=0;i+4<=chunk[2].length;i+=4) {
                    const c = parseInt(chunk[2].slice(i,i+4),16);
                    text += c===111 ? "°" : c>=3 && c<=97 ? String.fromCharCode(c+29) : "?";
                }
            }
        }
        if (text.trim()) words.push(text.trim());
    }
    const all = words.join(" ");
    const notes = [];
    if (/BEND DIRECTION ANGLE RADIUS/i.test(all)) {
        for (let i=0;i<words.length;i++) {
            if (!/^(Up|Down)$/i.test(words[i])) continue;
            let n=1;
            while (/^(Up|Down)$/i.test(words[i+n])) n++;
            for (let k=0;k<n;k++) {
                const a=/^(\d+(?:\.\d+)?)\s*°$/.exec(words[i+n+k]);
                const r=/^R\s*(\d+(?:\.\d+)?)$/i.exec(words[i+2*n+k]);
                if (!a || !r) return [];
                notes.push({dir:words[i+k].toUpperCase(),angle:+a[1],radius:+r[1]});
            }
            i+=n*3-1;
        }
    } else {
        for (const m of all.matchAll(/\b(Up|Down)\s*(\d+(?:\.\d+)?)\s*°\s*R\s*(\d+(?:\.\d+)?)/ig))
            notes.push({dir:m[1].toUpperCase(),angle:+m[2],radius:+m[3]});
    }
    return notes;
}
async function readDrawing(bytes) {
    if (bytes.length>4000000) throw Error("Large PDF");
    const decoder=new TextDecoder("latin1"), raw=decoder.decode(bytes), notes=[];
    const header=/<<\s*(?:\/Filter\s*\/FlateDecode\s*\/Length\s+(\d+)|\/Length\s+(\d+)\s*\/Filter\s*\/FlateDecode)\s*>>\s*stream\r?\n/g;
    let match, remaining=12000000, streams=0;
    while ((match=header.exec(raw))) {
        const start=header.lastIndex, end=start+Number(match[1]||match[2]);
        if (++streams>256 || end>bytes.length) throw Error("Invalid PDF");
        header.lastIndex=end;
        const reader=new Blob([bytes.subarray(start,end)]).stream()
            .pipeThrough(new DecompressionStream("deflate")).getReader();
        let content="";
        while (true) {
            const {value,done}=await reader.read();
            if (done) break;
            remaining-=value.length;
            if (remaining<0) {await reader.cancel();throw Error("Large stream");}
            content+=decoder.decode(value);
        }
        notes.push(...drawingNotes(content));
    }
    return notes;
}
function applyNotes(bends,notes) {
    for (const b of bends) { b.angle=null; b.radius=null; }
    // Never assign mixed angles by PDF row order or DXF entity order.
    const sameCounts=list=>["UP","DOWN"].every(dir=>list.filter(b=>b.dir===dir).length===notes.filter(n=>n.dir===dir).length);
    if (!sameCounts(bends)) {
        // A slot can split a centreline. Join only collinear fragments when
        // the drawing independently confirms the resulting direction counts.
        if (!notes.length || bends.length>512) return;
        const joined=[];
        for (const b of bends) {
            const c=joined.find(f=>f.dir===b.dir && Math.abs(cross(f.u,b.u))<1e-6 &&
                Math.abs(cross(sub(b.a,f.a),f.u))<0.005 && Math.abs(cross(sub(b.b,f.a),f.u))<0.005);
            if (!c) {joined.push({...b,segments:[[b.a,b.b]]});continue;}
            const lo=dot(sub(b.a,c.a),c.u), hi=dot(sub(b.b,c.a),c.u);
            const begin=Math.min(0,lo,hi), end=Math.max(c.length,lo,hi);
            c.segments.push([b.a,b.b]);
            c.b=along(c.a,c.u,end);c.a=along(c.a,c.u,begin);c.length=end-begin;
        }
        if (!sameCounts(joined)) return;
        bends.splice(0,bends.length,...joined);
    }
    for (const b of bends) {
        const group=notes.filter(n=>n.dir===b.dir), f=group[0];
        if (f && group.every(n=>n.angle===f.angle && n.radius===f.radius) && f.angle>0 && f.angle<180) {
            b.angle=f.angle; b.radius=f.radius;
        }
    }
}

const rad=Math.PI/180;
const dot=(a,b)=>a[0]*b[0]+a[1]*b[1];
const cross=(a,b)=>a[0]*b[1]-a[1]*b[0];
const sub=(a,b)=>[a[0]-b[0],a[1]-b[1]];
const along=(p,u,d)=>[p[0]+u[0]*d,p[1]+u[1]*d];
const clamp=(x,a,b)=>Math.min(b,Math.max(a,x));
function flatPattern(entities) {
    const bends=[], edges=[];
    const named=entities.some(e=>/^OUTER_LOOP$/i.test(e[1]));
    let unknown=false;
    for (const [type,layer,x,y,x2,y2,r,start,sweep] of entities) {
        const m=/^(UP|DOWN)_CENTERLINES?$/i.exec(layer);
        const a=[x,y], b=[x2,y2];
        if (m && type==="L") {
            const length=Math.hypot(x2-x,y2-y);
            if (length>0.001) {
                const u=[(x2-x)/length,(y2-y)/length];
                bends.push({id:bends.length+1,a,b,u,length,dir:m[1].toUpperCase(),angle:null,radius:null});
            }
            continue;
        }
        if (!/^(OUTER_LOOP|INTERIOR_LOOPS?)$/i.test(layer) && (named || layer!=="0")) {
            if (!/ETCH/i.test(layer)) unknown=true;
            continue;
        }
        if (type==="L") edges.push([a,b]);
        else {
            const steps=clamp(Math.ceil(sweep/3),4,120);
            const point=t=>[x+r*Math.cos(t*rad),y+r*Math.sin(t*rad)];
            let last=point(start);
            for (let j=1;j<=steps;j++) {
                const next=point(start+sweep*j/steps);
                edges.push([last,next]); last=next;
            }
        }
    }
    return {bends,edges,unknown};
}
// Section perpendicular to the selected line. Only the contiguous interval
// of metal at this station participates. Never bridge a slot or an open edge.
function section(pattern,index,station) {
    const {bends,edges}=pattern, b=bends[index], u=b.u, v=[-u[1],u[0]];
    const p=along(b.a,u,b.length*station), cuts=[];
    const intersects=f=>!f.segments || f.segments.some(([a,z])=>dot(sub(a,p),u)*dot(sub(z,p),u)<=0);
    if (!intersects(b)) return {error:"Between bend segments. Move the section marker."};
    for (const [a,z] of edges) {
        const da=dot(sub(a,p),u), dz=dot(sub(z,p),u);
        if ((da>0)===(dz>0)) continue;
        cuts.push(dot(sub(along(a,sub(z,a),da/(da-dz)),p),v));
    }
    cuts.sort((a,b)=>a-b);
    const k=cuts.findIndex(x=>x>=0);
    if (cuts.length%2 || k<1 || !(k%2) || cuts[k]<1e-5 || cuts[k-1]>-1e-5)
        return {error:"No continuous metal at this section. Move the section marker or check the DXF."};
    const ends=[cuts[k-1],cuts[k]], sides=[[],[]];
    let omitted=0;
    for (let i=0;i<index;i++) {
        const f=bends[i], da=dot(sub(f.a,p),u), dz=dot(sub(f.b,p),u);
        const x=dot(sub(f.a,p),v);
        if (Math.abs(cross(f.u,u))>0.0001 || da*dz>0 || !intersects(f) || x<=ends[0] || x>=ends[1]) {omitted++;continue;}
        if (Math.abs(x)<0.001) return {error:"Coincident bends at this section. Check the DXF."};
        if (!(f.angle>0 && f.angle<180)) return {error:"Enter the rotation for earlier bend B"+f.id+"."};
        sides[+(x>0)].push({d:Math.abs(x),turn:f.angle*(f.dir===b.dir?1:-1)});
    }
    for (let i=0;i<2;i++) {
        sides[i].sort((a,b)=>a.d-b.d);
        sides[i].push({d:Math.abs(ends[i]),turn:0});
    }
    return {p,v,ends,sides,omitted,interrupted:cuts.length>2};
}
function pose(sec,angle,t) {
    const half=angle*rad/2, h=t.thick/2, V=t.opening/2;
    const z=h/Math.cos(half)-V*Math.tan(half);
    const apex=z+h/Math.cos(half);
    const body=t.width/2, neck=body/Math.tan(t.punch*rad/2);
    const punch=[[0,apex],[body,apex+neck],[body,apex+t.height],[-body,apex+t.height],[-body,apex+neck]];
    const depth=V/Math.tan(t.die*rad/2), W=t.base/2;
    const die=[[-W,0],[-V,0],[0,-depth],[V,0],[W,0],[W,-t.block],[-W,-t.block]];
    const sheet=[[0,z]];
    let center=0;
    for (let i=0;i<2;i++) {
        let point=[0,z], a=half, distance=0;
        for (const f of sec.sides[i]) {
            point=along(point,[(2*i-1)*Math.cos(a),Math.sin(a)],f.d-distance);
            if (i) sheet.push(point);
            else {sheet.unshift(point);center++;}
            distance=f.d; a+=f.turn*rad;
        }
    }
    return {punch,die,sheet,center};
}
function pointGap(p,a,b) {
    const v=sub(b,a), t=clamp(dot(sub(p,a),v)/(dot(v,v)||1),0,1);
    return Math.hypot(...sub(p,along(a,v,t)));
}
function segmentGap(a,b,c,d) {
    const u=sub(b,a),v=sub(d,c),w=sub(c,a),det=cross(u,v);
    if (Math.abs(det)>1e-10) {
        const t=cross(w,v)/det, s=cross(w,u)/det;
        if (t>=0 && t<=1 && s>=0 && s<=1) return 0;
    }
    return Math.min(pointGap(a,c,d),pointGap(b,c,d),pointGap(c,a,b),pointGap(d,a,b));
}
function polygonGap(a,b,poly) {
    let gap=Infinity,inside=false;
    for (let i=0;i<poly.length;i++) {
        const c=poly[i],d=poly[(i+1)%poly.length];
        gap=Math.min(gap,segmentGap(a,b,c,d));
        if ((c[1]>a[1])!==(d[1]>a[1]) && a[0]<c[0]+(a[1]-c[1])*(d[0]-c[0])/(d[1]-c[1])) inside=!inside;
    }
    return inside?0:gap;
}
function checkStroke(sec,angle,t) {
    const result={};
    function record(label,gap,at) {
        if (!result[label] || gap<result[label].gap) result[label]={gap,at};
    }
    const steps=Math.ceil(angle/2);
    for (let n=0;n<=steps;n++) {
        const at=angle*n/steps,half=at*rad/2;
        const {sheet,center,punch,die}=pose(sec,at,t);
        // Project the shoulder onto the flat sheet's mid-plane.
        const support=(t.opening/2-t.thick/2*Math.sin(half))/Math.cos(half);
        record("Shoulder support",Math.min(sec.sides[0][0].d,sec.sides[1][0].d)-support,at);
        for (let i=1;i<sheet.length;i++) {
            const a=sheet[i-1],b=sheet[i];
            // Intended contact at the active punch tip and die shoulders is excluded.
            if (i!==center && i!==center+1) {
                record("Flange / punch",polygonGap(a,b,punch)-t.thick/2,at);
                record("Flange / die",polygonGap(a,b,die)-t.thick/2,at);
            }
            for (let j=1;j<i-1;j++)
                record("Sheet / sheet",segmentGap(a,b,sheet[j-1],sheet[j])-t.thick,at);
        }
    }
    return result;
}
