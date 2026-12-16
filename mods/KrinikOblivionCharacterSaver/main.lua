-- Place a native page beside the stock editor pages, keeping Q/E on the original pages.
local preset=require("appearance")
local portrait=require("portrait")
local menuClass="WBP_Modern_CharacterCreationMenu_C"
local menuPath="/Game/UI/Modern/GameMenuLayer/CharacterCreation/WBP_Modern_CharacterCreationMenu."..menuClass
local common="/Game/UI/Modern/GameMenuLayer/CharacterCreation/Common/WBP_Modern_CharacterCreation_"
local function path(s) return common..s..".WBP_Modern_CharacterCreation_"..s.."_C" end
local tabEvent="BndEvt__WBP_Modern_CharacterCreation_HeaderButton_Button_K2Node_ComponentBoundEvent_0_OnButtonPressedEvent__DelegateSignature"
local footerEvent="BndEvt__WBP_Modern_CharacterCreation_PageFooter_FooterButton_K2Node_ComponentBoundEvent_3_CommonButtonBaseClicked__DelegateSignature"
local function valid(w) return w and w:IsValid() end
local function log(text) print("[KrinikOblivionCharacterSaver] "..tostring(text).."\n") end
local current,hooked
local function modal(s,mode)
    s.mode=mode
    s.menu.Header:SetIsEnabled(not mode)
    s.content:SetVisibility(mode and 3 or 4)
    s.cover:SetVisibility(mode and 0 or 1)
    s.dialog:SetVisibility(mode and 0 or 1)
    if not mode then return end
    local text={
        export=s.ru and "Вы хотите сохранить текущие настройки вашего героя в файл?" or "Save your current character settings to a file?",
        import=s.ru and "Вы хотите загрузить героя из файла %s? Настройки текущего героя будут переопределены загруженным героем." or "Load the character from %s? This replaces your current character settings.",
        delete=s.ru and "Вы уверены, что хотите навсегда удалить файл героя %s?" or "Permanently delete the character file %s?",
        name=s.ru and "Введите имя файла" or "Enter a file name"
    }
    local titles=s.ru and {import="Импорт",export="Экспорт",delete="Удалить",name="Имя файла"}
        or {import="Import",export="Export",delete="Delete",name="File name"}
    s.dialogTitle:SetTitleText(FText(titles[mode]))
    s.prompt.Slot:SetPosition({X=78,Y=mode=="name" and 140 or 153})
    s.prompt:SetText(FText(text[mode]:format('"'..(s.slot or "")..'"')))
    s.input:SetVisibility(mode=="name" and 0 or 1)
    s.inputLine:SetVisibility(mode=="name" and 3 or 1)
    s.dialogError:SetText(FText(""))
    s.buttons.yes.Label:SetText(FText(mode=="name" and (s.ru and "Сохранить" or "Save") or (s.ru and "Да" or "Yes")))
    s.buttons.no.Label:SetText(FText(mode=="name" and (s.ru and "Отмена" or "Cancel") or (s.ru and "Нет" or "No")))
    if mode=="name" then
        s.input:SetText(FText(""))
        s.input:SetKeyboardFocus()
    end
end
local function switch(s,on)
    local m=s.menu
    modal(s,nil)
    s.open=on
    s.panel:SetVisibility(on and 4 or 1)
    m.PageSwitcher:SetVisibility(on and 2 or s.visibility)
    s.tab:SetIsSelected(on)
    local index=m.Header.CurrentIndex
    if index>=0 and index<5 then m.Header.ButtonsBox:GetChildAt(index):SetIsSelected(not on) end
end
local created=require("created")
local function paint(s,message)
    local active=s.slot~=nil
    for i,b in ipairs(s.rows) do
        b:SetSelectionState(s.files[i]==s.slot)
    end
    s.buttons.import:SetIsEnabled(false)
    s.buttons.delete:SetIsEnabled(active)
    s.card:SetVisibility(1)
    s.original=nil
    if active then
        local data,raw=preset.data(s.slot)
        s.original=raw
        s.photo:SetBrushFromTexture(preset.preview(s.menu,data.PortraitPNG),false)
        local sex=data.Sex==0 and (s.ru and "Мужской" or "Male") or (s.ru and "Женский" or "Female")
        local name=data.Name~="" and data.Name or (s.ru and "Без имени" or "Unnamed")
        local rows={name,data.RaceLabel,sex,data.Origin,created(data.CreatedOn,s.ru)}
        for i,b in ipairs(s.stats) do b:SetText(FText(rows[i] or "—")) end
        s.card:SetVisibility(4)
        s.buttons.import:SetIsEnabled(true)
    end
    s.info:SetText(FText(message or (#s.files==0 and (s.ru and "Нет сохранённых героев" or "No saved characters") or "")))
end
local function refresh(s,notice)
    s.files=preset.files()
    s.scroll:ClearChildren()
    for i in ipairs(s.rows) do s.buttons[i]=nil end
    s.rows={}
    for i,name in ipairs(s.files) do
        local button=s.makeRow(i,name)
        s.rows[i]=button
        if s.slot==name then s.scroll:ScrollWidgetIntoView(button,false,0,0) end
    end
    paint(s,notice)
end
local function startExport(s,file)
    if s.request then return end
    local token={}
    s.request=token
    local function active()
        if current~=s or s.request~=token then return end
        if not valid(s.menu) or not valid(s.dialog) or s.mode~="name" or not s.menu:IsVisible()
            or not s.dialog:IsVisible() or not valid(s.input)
            or s.input:GetText():ToString():gsub("%.[jJ][sS][oO][nN]$","")~=file then
            s.request=nil
            return
        end
        return s.menu
    end
    local function complete(raw)
        preset.save(file,s.menu,raw)
        s.request=nil
        s.slot=file
        modal(s,nil)
        refresh(s,s.ru and "Герой сохранен" or "Character saved")
        log("export completed")
    end
    local function fail(err)
        if current~=s or s.request~=token then return end
        s.request=nil
        log(err)
        if not valid(s.dialogError) then return end
        local text=s.ru and "Ошибка файла героя" or "Character file error"
        if err=="blink" then
            text=s.ru and "Глаза закрыты. Повторите снимок" or "Eyes closed. Try again."
        end
        s.dialogError:SetText(FText(text))
    end
    local ok,err=pcall(portrait.take,s.menu,active,complete,fail)
    if not ok then fail(err) end
end

local function press(s,k)
    if not valid(s.menu) or not valid(s.panel) then return end
    if s.mode then
        if k=="no" then s.request=nil;modal(s,nil);return end
        if k~="yes" then return end
        local mode=s.mode
        if mode=="export" then modal(s,"name");return end
        if mode=="name" then
            local file=s.input:GetText():ToString():gsub("%.[jJ][sS][oO][nN]$","")
            if not preset.validName(file) then
                s.dialogError:SetText(FText(s.ru and "До 24 букв и цифр, пробел, дефис или _" or "Use up to 24 letters, digits, spaces, - or _"))
                return
            end
            if preset.exists(file) then
                s.dialogError:SetText(FText(s.ru and "Такой файл уже есть" or "File already exists"))
                return
            end
            return startExport(s,file)
        elseif mode=="import" then
            local ok=preset.load(s.slot,s.menu,s.original)
            modal(s,nil)
            if ok then s.info:SetText(FText(s.ru and "Герой загружен" or "Character loaded"))
            else s.info:SetText(FText(s.ru and "Выберите ту же расу и пол" or "Match the race and sex")) end
        elseif mode=="delete" then
            preset.remove(s.slot,s.original)
            s.slot=nil
            modal(s,nil)
            refresh(s,s.ru and "Файл удалён" or "File deleted")
        end
        log(mode.." completed")
        return
    end
    if k=="tab" then
        if not s.open then s.visibility=s.menu.PageSwitcher:GetVisibility();s.slot=nil;refresh(s) end
        switch(s,not s.open)
        return
    end
    if not s.open then return end
    if k=="back" then switch(s,false);return end
    if type(k)=="number" then
        if s.files[k]==s.slot then s.slot=nil else s.slot=s.files[k] end
        paint(s)
    elseif k=="export" or ((k=="delete" or k=="import") and s.slot) then
        modal(s,k)
    end
end
local function handle(obj,k)
    local s=current
    if not s or not valid(s.menu) or not valid(obj) then return end
    if k=="tab" then
        if not valid(s.tab) or obj:GetAddress()~=s.tab:GetAddress() then
            if s.open then switch(s,false) end
            return
        end
    elseif k=="item" then
        k=nil
        for key,b in pairs(s.buttons) do
            if valid(b) and obj:GetAddress()==b:GetAddress() then k=key;break end
        end
        if not k then return end
    elseif not valid(s.footer) or obj:GetAddress()~=s.footer:GetAddress() then return end
    local ok,err=pcall(press,s,k)
    if not ok then
        log(err)
        local field=s.mode and s.dialogError or s.info
        field:SetText(FText(s.ru and "Ошибка файла героя" or "Character file error"))
    end
end
-- The active keyboard map may contain only None and a shoulder button.
-- Leave mapped keys, controller hints and bindings alone. Keep the space
-- so the page titles do not move on an input method change.
local function syncHints(header)
    if not valid(header) or not valid(header.HorizontalBox) then return end
    local bar=header.HorizontalBox
    for _,i in ipairs({0,bar:GetChildrenCount()-1}) do
        local hint=bar:GetChildAt(i)
        if valid(hint) then
            local name=hint:GetFName():ToString()
            if name=="TabButton_Right" or name=="TabButton_Left" then
                local box=hint.KeyboardOverlay
                local label=hint.InputKeyText
                if valid(box) and box:IsVisible() and valid(label) and valid(label.text_block)
                    and label.text_block:GetText():ToString()=="None" then
                    box:SetVisibility(2)
                end
            end
        end
    end
end
local function attach(m)
    if not valid(m) or not valid(m.Header) or not valid(m.PageSwitcher) or not valid(m.PageSwitcher.RacePage) then return false end
    local h=m.Header
    if current and valid(current.menu) and current.menu:GetAddress()==m:GetAddress() and valid(current.tab) then return true end
    local box=h.ButtonsBox
    if not valid(box) or box:GetChildrenCount()~=5 or not valid(m.PageSwitcher:GetParent()) then return false end
    local ui=StaticFindObject("/Script/UMG.Default__WidgetBlueprintLibrary")
    local locale=StaticFindObject("/Script/Engine.Default__KismetInternationalizationLibrary")
    local ru=locale:GetCurrentLanguage():ToString():sub(1,2)=="ru"
    local s={menu=m,ru=ru,rows={},page=1,buttons={},open=false,event=tabEvent}
    local frame=m.PageSwitcher:GetParent()
    local panel=StaticConstructObject(StaticFindObject("/Script/UMG.CanvasPanel"),frame:GetOuter(),FName("KrinikPresetsPage"))
    assert(valid(panel),"Canvas unavailable")
    s.panel=panel
    panel:SetVisibility(1)
    local slot=frame:GetParent():AddChildToCanvas(panel)
    slot:SetLayout(frame.Slot:GetLayout())
    slot:SetZOrder(frame.Slot:GetZOrder()+1)
    local tree=frame:GetOuter()
    local function raw(cls,n)
        return StaticConstructObject(StaticFindObject("/Script/UMG."..cls),tree,FName("KCS"..n))
    end
    local function place(parent,w,x,y,width,height)
        local at=parent:AddChildToCanvas(w)
        at:SetPosition({X=x,Y=y})
        at:SetSize({X=width,Y=height})
        return w
    end
    local function widget(cls)
        return ui:Create(m,cls,m:GetOwningPlayer())
    end
    s.content=place(panel,raw("CanvasPanel","Content"),0,0,938,853)
    local function sheet(parent,name,width,height)
        local bg=place(parent,raw("Image",name),0,0,width,height)
        bg:SetBrush(m.Background.Image.Brush)
        bg:SetVisibility(3)
    end
    s.cover=raw("CanvasPanel","Shade")
    local overlay=frame:GetParent():GetParent()
    local overlayslot=overlay:AddChildToOverlay(s.cover)
    overlayslot:SetHorizontalAlignment(0)
    overlayslot:SetVerticalAlignment(0)
    local shade=raw("Border","Dim")
    shade:SetBrushColor({R=.008,G=.006,B=.004,A=.68})
    local all=s.cover:AddChildToCanvas(shade)
    all:SetAnchors({Minimum={X=0,Y=0},Maximum={X=1,Y=1}})
    all:SetOffsets({Left=0,Top=0,Right=0,Bottom=0})
    s.dialog=place(s.cover,raw("CanvasPanel","Dialog"),0,0,938,530)
    s.dialog.Slot:SetAnchors({Minimum={X=.5,Y=.5},Maximum={X=.5,Y=.5}})
    s.dialog.Slot:SetAlignment({X=.5,Y=.5})
    s.dialog.Slot:SetPosition({X=0,Y=0})
    s.dialog.Slot:SetSize({X=938,Y=530})
    sheet(s.dialog,"DialogPaper",938,530)
    s.cover:SetVisibility(1)
    s.dialog:SetVisibility(1)
    local root=s.content
    local body=m.PageSwitcher.RacePage.WBP_RacePage_BodyScrollbox
    local source=body.RaceLabel.text_block
    local function line(parent,n,x,y,width,height,pt)
        local b=place(parent,widget(body.RaceLabel:GetClass()),x,y,width,height)
        b:SetFont(source.Font)
        b:SetColor(source.ColorAndOpacity)
        b:SetFontSize(pt)
        b.text_block:SetJustification(1)
        b:SetText(FText(""))
        return b
    end
    local function title(parent,text,y,center)
        center=center or 469
        local b=place(parent,widget(StaticFindObject(path("CategoryTitle"))),265,y,408,62)
        b:SetTitleText(FText(text)); if parent==s.dialog then s.dialogTitle=b end
        -- The original origin heading consists of three widgets, including two mirrored ornaments.
        for _,a in ipairs(FindAllOf("WBP_Modern_CharacterCreation_CategoryTitle_C") or {}) do
            if a:IsValid() and a:GetFName():ToString()=="ArchetypeTitle" and a:GetFullName():find(m:GetFName():ToString(),1,true) then
                local holder=a:GetParent()
                for _,j in ipairs({0,2}) do
                    local original=holder:GetChildAt(j)
                    local mark=place(parent,widget(original:GetClass()),j==0 and center-306 or center+124,y+24,182,17)
                    mark.Image:SetBrush(original.Image.Brush)
                    mark:SetRenderScale({X=j==0 and -1 or 1,Y=1})
                    mark:SetVisibility(3)
                end
                break
            end
        end
    end
    local itemClass=body.ArchetypeButtonWrapper_A.IDButtonText:GetClass()
    local function item(parent,key,x,y,width,text)
        local b=place(parent,widget(itemClass),x,y,width,67)
        b.Label:SetText(FText(text))
        b:SetSelectionState(false)
        s.buttons[key]=b
        return b
    end
    title(root,ru and "Облики" or "Presets",26)
    local scroll=raw("ScrollBox","Scroll")
    for _,a in ipairs(FindAllOf("VModernScrollBox") or {}) do
        if a:IsValid() and a:GetFullName():find("WBP_RacePage_BodyScrollbox") then
            scroll.WidgetBarStyle=a.WidgetBarStyle
            scroll.WidgetStyle=a.WidgetStyle
            scroll.ScrollbarThickness=a.ScrollbarThickness
            scroll.ScrollbarPadding=a.ScrollbarPadding
            break
        end
    end
    place(root,scroll,85,105,784,435)
    s.scroll=scroll
    s.makeRow=function(i,name)
        local box=StaticConstructObject(StaticFindObject("/Script/UMG.SizeBox"),tree)
        box:SetHeightOverride(62)
        local b=widget(itemClass)
        box:AddChild(b)
        scroll:AddChild(box)
        -- The native origin button assumes a short race label. Expand its two SizeBoxes for filenames.
        local textBox=b.Label:GetParent()
        textBox:ClearWidthOverride()
        textBox:SetMaxDesiredWidth(662)
        textBox:GetParent():GetParent():GetParent():SetWidthOverride(748)
        b.Label:SetText(FText(name))
        b:SetSelectionState(false)
        s.buttons[i]=b
        return b
    end
    s.card=place(root,raw("CanvasPanel","Card"),992,0,734,853)
    sheet(s.card,"CardPaper",734,853)
    s.photo=place(s.card,raw("Image","Portrait"),119,10,496,486)
    local torn=place(s.card,raw("Image","Deckle"),119,10,496,486)
    local renderer=StaticFindObject("/Script/Engine.Default__KismetRenderingLibrary")
    local texture=renderer:ImportFileAsTexture2D(m,"ue4ss/Mods/KrinikOblivionCharacterSaver/edge.png")
    assert(valid(texture),"Portrait edge texture")
    torn:SetBrushFromTexture(texture,false)
    torn:SetVisibility(3)
    s.stats={}
    for i,text in ipairs(ru and {"Имя","Раса","Пол","Происхождение","Дата создания"} or {"Name","Race","Sex","Origin","Created"}) do
        local y=495+(i-1)*49
        local field=line(s.card,"Field"..i,50,y,290,58,8)
        field.text_block:SetJustification(0)
        field:SetText(FText(text))
        s.stats[i]=line(s.card,"Stat"..i,328,y,352,58,9)
        s.stats[i].text_block:SetJustification(2)
    end
    s.card:SetVisibility(1)
    s.info=line(root,"Notice",57,560,824,50,9)
    title(root,ru and "Действия" or "Actions",604)
    item(root,"import",95,680,350,ru and "Импорт" or "Import")
    item(root,"export",493,680,350,ru and "Экспорт" or "Export")
    item(s.card,"delete",178,775,378,ru and "Удалить" or "Delete")
    s.footer=place(root,widget(m.PageSwitcher.RacePage.PageFooter:GetClass()),40,769,858,84)
    s.footer:SetFooterText(FText(ru and "Назад" or "Back"))
    s.footer:SetSideButtonEnable(false,false)
    title(s.dialog,ru and "Облики" or "Presets",44)
    s.prompt=line(s.dialog,"Prompt",78,133,782,217,10)
    s.prompt.text_block:SetAutoWrapText(true)
    local input=raw("EditableText","FileName")
    input.WidgetStyle.Font=source.Font
    input.WidgetStyle.ColorAndOpacity=source.ColorAndOpacity
    s.input=place(s.dialog,input,135,246,668,62)
    input:SetJustification(1)
    input:SetHintText(FText(ru and "Имя файла" or "File name"))
    s.inputLine=line(s.dialog,"Rule",135,289,668,40,8)
    s.inputLine:SetText(FText("───────────────────────────"))
    s.dialogError=line(s.dialog,"Error",64,310,810,64,8)
    item(s.dialog,"yes",106,390,345,ru and "Да" or "Yes")
    item(s.dialog,"no",487,390,345,ru and "Нет" or "No")
    if not hooked then
        local function hook(obj,ev,key)
            local target=obj:GetClass():GetFullName():match("^[^ ]+ (.+)$")
            RegisterHook(target..":"..ev,function(ctx) handle(ctx:get(),key) end)
        end
        hook(box:GetChildAt(0),tabEvent,"tab")
        hook(s.buttons.import,"BP_OnClicked","item")
        hook(s.footer,footerEvent,"back")
        hook(s.footer,"LeftButtonClick","prev")
        hook(s.footer,"RightButtonClick","next")
        local pendingHint=false
        local function refreshHint(ctx)
            if pendingHint or not current or not valid(current.menu) then return end
            local hint=ctx:get()
            if not valid(hint) or not valid(hint:GetParent())
                or hint:GetParent():GetAddress()~=current.menu.Header.HorizontalBox:GetAddress() then return end
            pendingHint=true
            ExecuteInGameThreadAfterFrames(1,function()
                pendingHint=false
                if current and valid(current.menu) then syncHints(current.menu.Header) end
            end)
        end
        local hintClass=h.HorizontalBox:GetChildAt(0):GetClass():GetFullName():match("^[^ ]+ (.+)$")
        RegisterHook(hintClass..":On Input Method Changed",refreshHint)
        RegisterHook(hintClass..":SetInputBrush",refreshHint)
        RegisterHook(menuPath..":GoToPage",function(ctx)
            local s=current
            if s and s.open and not s.mode and valid(s.menu) and valid(ctx:get()) and ctx:get():GetAddress()==s.menu:GetAddress() then
                switch(s,false)
            end
        end)
        hooked=true
    end
    s.buttons.import:SetIsEnabled(false)
    s.buttons.delete:SetIsEnabled(false)
    s.tab=ui:Create(m,box:GetChildAt(0):GetClass(),m:GetOwningPlayer())
    box:AddChildToHorizontalBox(s.tab):SetPadding(h.ButtonPadding)
    s.tab:UpdateText(FText(ru and "Облики" or "Presets"))
    current=s
    syncHints(h)
    log("Character editor ready")
    return true
end
-- UE4SS 4 delivers the editor creation event before the UMG tree is built.
-- Schedule one game-thread pass after construction; no background scan loop.
local pending,constructHook=false,nil
local function schedule()
    if pending then return end
    pending=true
    ExecuteInGameThreadAfterFrames(3,function()
        pending=false
        local ok,result=pcall(function()
            local fn=StaticFindObject(menuPath..":Construct")
            if valid(fn) and constructHook~=fn:GetAddress() then
                RegisterHook(menuPath..":Construct",function(ctx)
                    local m=ctx:get()
                    if not valid(m) then return end
                    local attached,ready=pcall(attach,m)
                    if not attached then log(ready) elseif not ready then schedule() end
                end)
                constructHook=fn:GetAddress()
            end
            -- A returned editor can still be hidden while the opening fade runs.
            -- attach checks the actual header and page switcher.
            local menus=FindAllOf(menuClass) or {}
            for _,m in ipairs(menus) do
                if valid(m) and m:IsVisible() and attach(m) then return true end
            end
            if #menus==1 and valid(menus[1]) then return attach(menus[1]) end
        end)
        if not ok then log(result) end
    end)
end
NotifyOnNewObject(menuPath,schedule)
schedule()
