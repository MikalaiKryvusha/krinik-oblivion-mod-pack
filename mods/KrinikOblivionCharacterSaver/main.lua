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
local syncInput
local function modal(s,mode)
    s.mode=mode
    if syncInput then ExecuteInGameThreadAfterFrames(1,function() syncInput() end) end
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
-- «Облики» is the editor's own sixth tab and page (research 199): a sixth label in every race's HeaderLabes makes the header
-- build the button (OnRaceChange → Populate) and the menu's GetMaxTabValue let E/Q and the bumpers reach it; the page is the
-- sixth child of the page switcher's WidgetSwitcher, so the menu's SwitchPage → NavigateToIndex(5) shows and hides it.
-- The mod draws nothing over the editor and only notes whether its page is open. [NOT-TESTED]
local PRESETS_INDEX=5
local function show(s,on)
    if on==s.open then return end
    modal(s,nil)
    s.open=on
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
-- The header's index is the one source: index 5 shows «Облики», any other index the stock page it names. [NOT-TESTED]
local function sync(s)
    if not s or not valid(s.menu) then return end
    local i=s.menu.Header.CurrentIndex
    if i~=PRESETS_INDEX then s.last=i end
    local on=i==PRESETS_INDEX
    if on and not s.open then s.slot=nil;refresh(s) end
    show(s,on)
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

-- LoadAsset inside a UI click hook stalls the game (bug 199, run 7), so the import runs on later game-thread passes:
-- race and sex first, through the editor's own race list and body buttons, then face, hair and name, then «Обзор».
local sexEvent="BndEvt__WBP_Modern_CharacterCreation_IdentityPage_BodyButtonWrapper_%s_K2Node_ComponentBoundEvent_%d_OnIDClicked__DelegateSignature"
local function raceItem(menu,race)
    local want=tostring(race):match("/([%w_]+)%.[%w_]+$")
    local view=menu.PageSwitcher.RacePage.RacePortraitTileView
    for i=0,view.TileView:GetNumItems()-1 do
        local item=view.TileView:GetItemAt(i)
        if item:GetName():ToString():gsub(" ","")==want then return view,item end
    end
    error("Unknown race "..tostring(want))
end
local function importLater(s,slot,original)
    s.info:SetText(FText(s.ru and "Загрузка героя…" or "Loading the character…"))
    local tries=0
    local function finish(ok,why)
        if not valid(s.menu) then return end
        if ok==true then
            s.info:SetText(FText(s.ru and "Герой загружен" or "Character loaded"))
            log("import completed "..slot)
            -- Press the «Обзор» header button like the player: the page and the header selection change together.
            local overview=s.menu.Header.ButtonsBox:GetChildAt(4)
            overview[tabEvent](overview)
        else
            s.info:SetText(FText(s.ru and "Не удалось загрузить героя" or "Could not load the character"))
            log("import failed "..slot..": "..tostring(why))
        end
    end
    local function apply()
        if not valid(s.menu) then return end
        local ok,res=pcall(function()
            if preset.mismatch(slot,original) and tries<30 then
                tries=tries+1
                ExecuteInGameThreadAfterFrames(2,apply)
                return "wait"
            end
            return preset.load(slot,s.menu,original)
        end)
        if ok and res=="wait" then return end
        finish(ok and res,res)
    end
    ExecuteInGameThreadAfterFrames(1,function()
        if not valid(s.menu) then return end
        local ok,err=pcall(function()
            local data=preset.data(slot)
            local race,sex=preset.current()
            if data.Race~=race then
                local view,item=raceItem(s.menu,data.Race)
                view:BP_OnItemClicked(item)
            end
            if data.Sex~=sex then
                local page=s.menu.PageSwitcher.IdentityPage
                local female=data.Sex==1
                page[sexEvent:format(female and "B" or "A",female and 1 or 0)](page,female and 1 or 0)
            end
        end)
        if not ok then return finish(false,err) end
        ExecuteInGameThreadAfterFrames(2,apply)
    end)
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
            modal(s,nil)
            importLater(s,s.slot,s.original)
            return
        elseif mode=="delete" then
            preset.remove(s.slot,s.original)
            s.slot=nil
            modal(s,nil)
            refresh(s,s.ru and "Файл удалён" or "File deleted")
        end
        log(mode.." completed")
        return
    end
    if not s.open then return end
    if k=="back" then
        local b=s.menu.Header.ButtonsBox:GetChildAt(s.last or 4)
        if valid(b) then b[tabEvent](b) end
        return
    end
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
    if k=="item" then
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
-- The stock keyboard map gives the next page no key: the right hint reads None and E is «Выбрать» (bug 199, run 8).
-- This mod binds E to the next page, so the right hint shows E to the right of all tabs. Another hint that reads None
-- is hidden. Controller hints and the stock bindings stay as they are; the space is kept so titles do not move.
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
                    if name=="TabButton_Right" then label.text_block:SetText(FText("E")) else box:SetVisibility(2) end
                end
            end
        end
    end
end
-- Keyboard pages (bug 199; owner 19 December 20:50: E and Q turn pages unless a name is being typed, then they type).
-- The game maps E to the next page in IMC_UI_Specific_Common_SwitchTab, but IMC_UI_Generic_BasicNavigation maps E to
-- «Выбрать» above it: E pressed whatever had focus (it changed the hero's sex on «Тело») and the hint read None.
-- Two small layers go above both while the editor is open: «Pages» E -> next page; «Typing» E and Q -> an empty action,
-- so the letters reach the text field and no page turns. Trigger: editor ready, page change, name field focus, dialog.
local NEXT_PAGE="/Game/Dev/Input/UserInterface/InputActions/Specific/Common/IA_UI_Specific_Common_NextMenu.IA_UI_Specific_Common_NextMenu"
local layers,idleAction,inputMode={},nil,nil
local function subsystem()
    local sub=FindFirstOf("EnhancedInputLocalPlayerSubsystem")
    return valid(sub) and sub or nil
end
-- The game's Accept action as its own keyboard map holds it (IMC_UI_Generic_BasicNavigation: E → IA_UI_Generic_Accept, probe kcskeys).
-- Called once, when the «Pages» layer is first built (the layer is kept), so one pass over the loaded contexts per session.
local function gameAccept()
    for _,ctx in ipairs(FindAllOf("InputMappingContext") or {}) do
        if valid(ctx) and ctx:GetFName():ToString()=="IMC_UI_Generic_BasicNavigation" then
            local maps=ctx.Mappings
            for i=1,#maps do
                local a=maps[i].Action
                if valid(a) and a:GetFName():ToString()=="IA_UI_Generic_Accept" then return a end
            end
        end
    end
end
local function layer(sub,name,keys)
    if valid(layers[name]) then return layers[name] end
    local ctx=StaticConstructObject(StaticFindObject("/Script/EnhancedInput.InputMappingContext"),sub,FName("KCS_"..name))
    for key,action in pairs(keys) do ctx:MapKey(action,{KeyName=FName(key)}) end
    layers[name]=ctx
    return ctx
end
local function setInput(mode)
    if mode==inputMode then return end
    local sub=subsystem()
    if not sub then return end
    for _,ctx in pairs(layers) do if valid(ctx) then sub:RemoveMappingContext(ctx,{}) end end
    inputMode=mode
    if mode=="pages" then
        local nextPage=StaticFindObject(NEXT_PAGE)
        if valid(nextPage) then
            local keys={E=nextPage}
            -- «Выбрать» keeps a keyboard key while E turns pages: Enter → the game's own Accept action (Nikolai, 19 December 23:29:
            -- Enter for «Выбрать», only in the editor; the empty footer icon of run 30). Other menus keep E: the layer lives only
            -- while the editor is open. [NOT-TESTED]
            if not valid(layers.Pages) then
                local accept=gameAccept()
                if accept then keys.Enter=accept else log("no game Accept action: Enter left unmapped") end
            end
            sub:AddMappingContext(layer(sub,"Pages",keys),10000,{})
        end
    elseif mode=="typing" then
        if not valid(idleAction) then
            idleAction=StaticConstructObject(StaticFindObject("/Script/EnhancedInput.InputAction"),sub,FName("KCS_Idle"))
        end
        sub:AddMappingContext(layer(sub,"Typing",{E=idleAction,Q=idleAction}),10000,{})
    end
    log("keyboard "..tostring(mode))
end
local function nameBox(s)
    local ok,box=pcall(function() return s.menu.PageSwitcher.OverviewPage.PlayerNameEditableText end)
    return ok and valid(box) and box or nil
end
-- The layer lives while the editor exists; its close event removes it (visibility is false while it fades in).
syncInput=function()
    local s=current
    if not s or not valid(s.menu) then return setInput(nil) end
    local box=nameBox(s)
    local ok,on=pcall(function() return box and box:GetIsEditing() end)
    setInput((s.mode or (ok and on)) and "typing" or "pages")
end
-- The sixth tab is data: one more label in HeaderLabes of every race in the editor's view model, once (a race that already has
-- it is left alone), then the header's own OnRaceChange rebuilds its buttons from the labels. The log line is the check that
-- the game reads the same rows: the current race must report six labels. [NOT-TESTED]
local function addTab(s)
    local m=s.menu
    local vm=m.VRaceSexMenuViewModel
    local race=vm:GetCurrentRace():ToString()
    local extended,added=pcall(function()
        local rows,n=vm.RaceModificationProperties,0
        for i=1,#rows do
            local labels=rows[i].HeaderLabes
            if #labels==PRESETS_INDEX then
                labels[PRESETS_INDEX+1]=FText(s.ru and "Облики" or "Presets")
                n=n+1
            end
        end
        return string.format("%d of %d races extended",n,#rows)
    end)
    local ok,seen=pcall(function() return #vm:GetRaceModificationProperties(race).HeaderLabes end)
    m.Header:OnRaceChange(race)
    s.tab=m.Header.ButtonsBox:GetChildAt(PRESETS_INDEX)
    log(string.format("tab labels: %s; race %s sees %s labels; header buttons %d",extended and added or ("error "..tostring(added)),
        race,ok and tostring(seen) or ("error "..tostring(seen)),m.Header.ButtonsBox:GetChildrenCount()))
end
local function attach(m)
    if not valid(m) or not valid(m.Header) or not valid(m.PageSwitcher) or not valid(m.PageSwitcher.RacePage) then return false end
    local h=m.Header
    if current and valid(current.menu) and current.menu:GetAddress()==m:GetAddress() and valid(current.tab) then return true end
    local box=h.ButtonsBox
    -- five stock buttons, or six when the view model already carries the sixth label from an earlier opening
    local buttons=valid(box) and box:GetChildrenCount() or 0
    if buttons~=PRESETS_INDEX and buttons~=PRESETS_INDEX+1 or not valid(m.PageSwitcher:GetParent()) then return false end
    local pages=m.PageSwitcher:GetSwitcher()
    if not valid(pages) or pages:GetChildrenCount()~=PRESETS_INDEX then return false end
    local ui=StaticFindObject("/Script/UMG.Default__WidgetBlueprintLibrary")
    local locale=StaticFindObject("/Script/Engine.Default__KismetInternationalizationLibrary")
    local ru=locale:GetCurrentLanguage():ToString():sub(1,2)=="ru"
    local s={menu=m,ru=ru,rows={},page=1,buttons={},open=false,event=tabEvent,index=h.CurrentIndex}
    local frame=m.PageSwitcher:GetParent()
    local tree=frame:GetOuter()
    -- The page is the switcher's sixth child: NavigateToIndex(5) shows it, every other index hides it. [NOT-TESTED]
    local panel=StaticConstructObject(StaticFindObject("/Script/UMG.CanvasPanel"),tree,FName("KrinikPresetsPage"))
    assert(valid(panel),"Canvas unavailable")
    s.panel=panel
    panel:SetVisibility(4)
    pages:AddChild(panel)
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
            -- Same frame first, so the hint never shows None for a frame (flicker the owner saw on E, 19 December).
            syncHints(current.menu.Header)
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
            if s and valid(s.menu) and valid(ctx:get()) and ctx:get():GetAddress()==s.menu:GetAddress() then sync(s) end
            -- «Обзор» puts the name field into editing on its own and E typed «у» (19 December): leave it unfocused,
            -- the player clicks the field to type. Then the keyboard layer follows the field.
            ExecuteInGameThreadAfterFrames(2,function()
                local t=current
                if not t or not valid(t.menu) then return end
                local box=nameBox(t)
                if t.menu.Header.CurrentIndex==4 and box and box:GetIsEditing() then box:StopEditText() end
                syncInput()
            end)
        end)
        -- The header changes its index on a press, E/Q and the controller bumpers; the mod notes whether its page is open.
        -- Populate now builds the sixth button from the labels itself, so nothing is re-added after it. [NOT-TESTED]
        local header="/Game/UI/Modern/GameMenuLayer/CharacterCreation/Common/WBP_Modern_CharacterCreation_Header.WBP_Modern_CharacterCreation_Header_C"
        RegisterHook(header..":SetButtonIndex",function() sync(current) end)
        RegisterHook(menuPath..":SwitchPage",function() sync(current) end)
        local function follow() ExecuteInGameThreadAfterFrames(1,function() syncInput() end) end
        for _,fn in ipairs({"/Game/UI/Modern/Prefabs/WBP_ModernPrefab_EditableText.WBP_ModernPrefab_EditableText_C:BndEvt__WBP_LegacyPrefab_EditableText_EditableText_K2Node_ComponentBoundEvent_1_VOnFocusEvent__DelegateSignature",
            "/Script/Altar.VAltarNavigableEditableText:StartEditText","/Script/Altar.VAltarNavigableEditableText:StopEditText"}) do
            local ok,err=pcall(RegisterHook,fn,follow)
            if not ok then log("no hook "..fn..": "..tostring(err)) end
        end
        RegisterHook(menuPath..":BP_OnDeactivated",function(ctx)
            if current and valid(current.menu) and valid(ctx:get()) and ctx:get():GetAddress()==current.menu:GetAddress() then setInput(nil) end
        end)
        -- Safety: in the world E is «Активировать»; any finished load drops the editor layers if the editor is gone.
        -- The cell load also finishes while the editor fades in (run 16), so ask whether the menu is activated, not visible.
        RegisterHook("/Script/Altar.VEnhancedAltarPlayerController:OnLoadFinished",function()
            local s=current
            local ok,active=pcall(function() return s.menu:IsActivated() end)
            if not s or not valid(s.menu) or (ok and not active) then setInput(nil) end
        end)
        hooked=true
    end
    s.buttons.import:SetIsEnabled(false)
    s.buttons.delete:SetIsEnabled(false)
    addTab(s)
    current=s
    -- The editor is still fading in (not visible yet): take the page layer now, so the game draws E from the first
    -- frame instead of None (owner saw None at the start, 19 December 20:56); re-check once it shows.
    setInput("pages")
    syncHints(h)
    ExecuteInGameThreadAfterFrames(45,function() syncInput() end)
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
