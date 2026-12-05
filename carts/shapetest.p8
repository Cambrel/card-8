pico-8 cartridge // http://www.pico-8.com
version 41
__lua__
-- tables keyed by names (1.8 keeps them "shaped"): everything a table does, checked
fails=0
function check(c,m) if not c then fails+=1 printh("fail "..m) end end
function keys(t) local n,s=0,0 for k,v in pairs(t) do n+=1 if type(v)=="number" then s+=v end end return n,s end
function gc() local _=stat(0) end

function _init()
 -- fields one at a time, read back, deleted, added again
 local p={} p.x=1 p.y=2 p.dx=3 p.dy=4 p.age=5 p.c=6
 check(p.x==1 and p.y==2 and p.c==6 and p.nope==nil,"fields")
 p.y=nil check(p.y==nil and select(1,keys(p))==5,"delete")
 p.y=7 check(p.y==7 and select(1,keys(p))==6,"re-add")
 local n,s=keys(p) check(s==1+7+3+4+5+6,"pairs sum")
 -- next() from each key reaches the end
 local seen=0 local k=next(p) while k do seen+=1 k=next(p,k) end check(seen==6,"next walk")
 -- a constructor
 local q={x=1,y=2,z=3} check(q.x+q.y+q.z==6,"constructor") q.w=4 check(q.w==4,"constructor grows")
 local r={x=1,[1]="a",y=2} check(r[1]=="a" and r.y==2,"mixed constructor")
 local u={x=9,10,20,30} check(#u==3 and u[3]==30 and u.x==9,"fields and list")
 -- a list part added later, then other keys
 local o={name="o"} add(o,"a") add(o,"b") o[#o+1]="c" check(#o==3 and o[2]=="b" and o.name=="o","append to object")
 o[10]="far" check(o[10]=="far" and #o>=3,"sparse after shaped")
 o[1.5]="half" check(o[1.5]=="half","float key") o[true]=1 check(o[true]==1,"bool key")
 o[o]=2 check(o[o]==2 and o.name=="o","table key")
 -- more names than a shape takes
 local big={} for i=1,40 do big["f"..i]=i end
 local bn,bs=keys(big) check(bn==40 and bs==820 and big.f33==33,"40 names")
 -- many objects, many layouts, then forgotten
 local objs={} for i=1,3000 do local e={} e.x=i e.y=-i if i%3==0 then e.z=1 end if i%5==0 then e.w=2 end add(objs,e) end
 local sx=0 for e in all(objs) do sx+=e.x+e.y+(e.z or 0) end check(sx==1000,"3000 objects")
 objs=nil gc()
 -- names made at run time stay the same strings after a collection
 local d={} for i=1,8 do d["k"..i]=i end
 gc() gc()
 check(d["k"..5]==5 and d["k"..8]==8,"runtime names after gc")
 -- metatables, classes, __index, __newindex
 local class={speed=3} class.__index=class
 function class.go(self) return self.x*self.speed end
 local inst=setmetatable({x=2},class) check(inst:go()==6 and inst.speed==3,"class")
 local log={} local prox=setmetatable({},{__newindex=function(t,k,v) add(log,k) rawset(t,k,v) end})
 prox.a=1 prox.a=2 prox.b=3 check(#log==2 and prox.a==2,"__newindex")
 check(rawget(inst,"speed")==nil and rawget(inst,"x")==2,"rawget")
 rawset(inst,"y",5) check(inst.y==5,"rawset")
 -- weak values: the table goes, the string stays
 local w=setmetatable({},{__mode="v"}) w.s="str" w.t={} gc() gc() check(w.s=="str" and w.t==nil,"weak values")
 local wk=setmetatable({},{__mode="k"}) wk.a={} gc() check(type(wk.a)=="table","weak keys, string key")
 local wkv=setmetatable({},{__mode="kv"}) wkv.a={} wkv.b="b" gc() gc() check(wkv.a==nil and wkv.b=="b","all weak")
 -- # and ipairs on an object with a list
 local l={tag="l"} for i=1,20 do l[i]=i end check(#l==20,"# with fields")
 local c=0 for i,v in ipairs(l) do c+=1 end check(c==20,"ipairs with fields")
 -- deleting during pairs is allowed
 local dd={a=1,b=2,c=3,d=4} for k in pairs(dd) do dd[k]=nil end check(next(dd)==nil,"clear in pairs")
 -- count/foreach/del on an object's list
 local m={id=1} add(m,"x") add(m,"y") del(m,"x") check(count(m)==1 and m[1]=="y","del on object")
 printh("shapetest "..fails.." failed")
end
