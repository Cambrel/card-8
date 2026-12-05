pico-8 cartridge // http://www.pico-8.com
version 41
__lua__
-- poke(a, ord(s,1,n)), poke(a, unpack(t)), poke(a, peek(b,n)): the same ram as one value at a time
pass,fails=0,0
function fill(a,n,seed) for i=0,n-1 do poke(a+i,(i*37+seed)%256) end end
function snap(a,n) local t={} for i=0,n-1 do t[i]=peek(a+i) end return t end
function case(name,a,n,fused,manual)
 local lo=max(a-64,0) local len=min(n+128,0x10000-lo)
 fill(lo,len,1) fused() local r1=snap(lo,len)
 fill(lo,len,1) manual() local r2=snap(lo,len)
 for i=0,len-1 do
  if r1[i]~=r2[i] then printh("fail "..name.." at "..(lo+i)..": "..r1[i].." vs "..r2[i]) fails+=1 return end
 end
 pass+=1
end
function one(w,a,v) if w==1 then poke(a,v) elseif w==2 then poke2(a,v) else poke4(a,v) end end
function pk(w) return w==1 and poke or w==2 and poke2 or poke4 end
function pe(w) return w==1 and peek or w==2 and peek2 or peek4 end

s="" for i=1,400 do s..=chr((i*73+11)%256) end
t={1,2.5,-1,300,"7","x",true,nil,0x1234.5678,-0.25,65535,"0x10",{}}

function _init()
 for w in all{1,2,4} do
  local p=pk(w)
  -- ord into poke, poke2, poke4
  case("ord"..w,0x4300,400*w,function() p(0x4300,ord(s,1,#s)) end,
   function() for i=1,#s do one(w,0x4300+(i-1)*w,ord(s,i)) end end)
  case("ord mid"..w,0x4400,40*w,function() p(0x4400,ord(s,7,33)) end,
   function() for i=7,39 do one(w,0x4400+(i-7)*w,ord(s,i)) end end)
  case("ord past end"..w,0x4400,40*w,function() p(0x4400,ord(s,390,33)) end,
   function() for i=390,400 do one(w,0x4400+(i-390)*w,ord(s,i)) end end)
  -- unpack into poke, poke2, poke4 (holes, strings, booleans, tables, fractions)
  case("unpack"..w,0x4800,13*w,function() p(0x4800,unpack(t,1,13)) end,
   function() for i=1,13 do one(w,0x4800+(i-1)*w,t[i]) end end)
  case("unpack range"..w,0x4800,6*w,function() p(0x4800,unpack(t,3,8)) end,
   function() for i=3,8 do one(w,0x4800+(i-3)*w,t[i]) end end)
  -- peek into poke of the same width: apart, overlapping either way, past the end of ram
  local q=pe(w)
  for d in all{-300,-3*w,-w,0,w,3*w,300} do
   case("peek"..w.." "..d,0x5000+d,100*w,function() p(0x5000+d,q(0x5000,100)) end,
    function() local v={} for i=0,99 do v[i]=q(0x5000+i*w) end for i=0,99 do one(w,0x5000+d+i*w,v[i]) end end)
  end
  -- mixed widths go the ordinary way
  case("peek4 into poke"..w,0x5400,30*w,function() p(0x5400,peek4(0x5500,30)) end,
   function() local v={} for i=0,29 do v[i]=peek4(0x5500+i*4) end for i=0,29 do one(w,0x5400+i*w,v[i]) end end)
  -- not straight into poke: another argument first, a table, a variable count kept
  case("two args"..w,0x5800,20*w,function() p(0x5800,9,ord(s,1,19)) end,
   function() one(w,0x5800,9) for i=1,19 do one(w,0x5800+i*w,ord(s,i)) end end)
  case("table"..w,0x5900,40*w,function() local v={ord(s,1,40)} p(0x5900,unpack(v)) end,
   function() for i=1,40 do one(w,0x5900+(i-1)*w,ord(s,i)) end end)
  -- the end of ram (the first run gives ram 0x8000-0xffff back and starts again)
  case("end of ram"..w,0xfff0,16,function() p(0xfff0,ord(s,1,40)) end,
   function() for i=1,40 do local a=0xfff0+(i-1)*w if a+w<=0x10000 then one(w,a,ord(s,i)) end end end)
 end
 -- what poke returns, and a cart's own poke left alone
 local r=poke(0x4300,ord(s,1,10))
 if r~=0 then printh("fail return "..tostr(r)) fails+=1 else pass+=1 end
 local real=poke
 poke=function(a,...) real(a,...) end
 case("own poke",0x4300,50,function() poke(0x4300,ord(s,1,50)) end,
  function() for i=1,50 do real(0x4300+i-1,ord(s,i)) end end)
 poke=real
 printh("sinktest "..pass.." passed, "..fails.." failed")
end
