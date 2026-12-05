pico-8 cartridge // http://www.pico-8.com
version 41
__lua__
-- 1.7: the map's width (0x5f57), cartdata's 64 numbers, stat(120/121), long string constants
fails=0
function check(c,m) if not c then fails+=1 printh("fail "..m) end end
long="0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz"
function _init()
 -- a 64-wide map: all 64 rows at 0x2000, cells past the width out of the map
 poke(0x5f57,64)
 mset(10,40,77) check(peek(0x2000+40*64+10)==77,"64 wide row 40")
 check(mget(10,40)==77,"mget 64 wide")
 mset(63,63,5) check(peek(0x2fff)==5,"last cell")
 check(mget(64,0)==0,"past the width")
 mset(0,64,9) check(peek(0x1000)==9,"row 64 at 0x1000")
 poke(0x5f57,128)
 mset(3,32,44) check(peek(0x1003)==44,"default row 32 at 0x1000")
 check(mget(128,0)==0 and mget(0,64)==0,"default edges")
 -- cartdata: 64 numbers, nothing past them
 cartdata("p8test_fix17")
 local pal0=peek(0x5f00)
 dset(64,1234) check(peek(0x5f00)==pal0,"dset 64 left the palette")
 check(dget(64)==0 and dget(200)==0,"dget past 63")
 dset(63,7) check(dget(63)==7,"dget 63")
 -- nothing dropped on the window
 check(stat(120)==false and stat(121)==false,"stat 120/121")
 -- long string constants (in flash): read, split, as keys, compared
 check(#long==72 and sub(long,11,13)=="abc","long sub")
 local parts=split(long,"z") check(#parts==3 and parts[1]=="0123456789abcdefghijklmnopqrstuvwxy","split long")
 local nums=split("10,20,30,40,50,60,70,80,90,100,110,120,130,140,150,160,170,180") check(nums[18]==180,"split numbers")
 local t={} t[long]=5 check(t["0123456789abcdefghijklmnopqrstuvwxyz".."0123456789abcdefghijklmnopqrstuvwxyz"]==5,"long key")
 check(ord(long,72)==ord("z"),"ord long")
 printh("fixtest17 "..fails.." failed")
end
