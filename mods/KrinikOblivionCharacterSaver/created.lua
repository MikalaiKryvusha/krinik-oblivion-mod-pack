local function created(iso,ru)
    local year,month,day=tostring(iso or ""):match("^(%d%d%d%d)%-(%d%d)%-(%d%d)$")
    if not year then return "—" end
    local m,d,y=tonumber(month),tonumber(day),tonumber(year)
    local leap=y%4==0 and (y%100~=0 or y%400==0)
    local days={31,leap and 29 or 28,31,30,31,30,31,31,30,31,30,31}
    if not days[m] or d<1 or d>days[m] then return "—" end
    local names=ru and {"Янв","Фев","Мар","Апр","Май","Июн","Июл","Авг","Сен","Окт","Ноя","Дек"}
        or {"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"}
    return names[m].." "..d..", "..year
end
return created
