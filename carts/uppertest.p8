pico-8 cartridge // http://www.pico-8.com
version 41
__lua__
-- uses ram 0x8000-0xffff three ways: the ram functions, the screen moved there, and @
t=0
function _init()
 memset(0x8000,0x77,256)
end
function _update()
 t+=1
end
function _draw()
 cls(1)
 print("peek "..peek(0x8000),4,4,7)
 poke(0x5f55,0x80)
 rectfill(0,0,40,10,8)
 poke(0x5f55,0x60)
 memcpy(0x6400,0x8000,0x200)
 print("@ ".. @0x8001 .." "..t,4,40,10)
 circfill(64+sin(t/60)*30,90,8,9)
end
