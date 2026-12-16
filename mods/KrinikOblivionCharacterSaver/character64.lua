local alphabet="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"
local encode,decode={},{}
for i=0,63 do
    encode[i]=alphabet:sub(i+1,i+1)
    decode[alphabet:byte(i+1)]=i
end
local M={}
function M.encode(s)
    local result={}
    for i=1,#s,3 do
        local a,b,c=s:byte(i,i+2)
        local v=(a<<16)|((b or 0)<<8)|(c or 0)
        result[#result+1]=encode[v>>18]..encode[(v>>12)&63]..(b and encode[(v>>6)&63] or "=")..(c and encode[v&63] or "=")
    end
    return table.concat(result)
end
function M.decode(s)
    assert(#s%4==0 and #s<=2097152 and s:match("^[%w+/]*=?=?$"),"Invalid portrait")
    local result={}
    for i=1,#s,4 do
        local a,b,c,d=s:byte(i,i+3)
        local v=(decode[a]<<18)|(decode[b]<<12)|((decode[c] or 0)<<6)|(decode[d] or 0)
        result[#result+1]=string.char(v>>16,(v>>8)&255,v&255)
    end
    local trim=s:sub(-2)=="==" and 2 or (s:sub(-1)=="=" and 1 or 0)
    local png=table.concat(result)
    return png:sub(1,#png-trim)
end
return M