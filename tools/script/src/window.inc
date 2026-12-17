struct MenuItem { int id; const wchar_t* label; };
static HMENU popup(std::initializer_list<MenuItem> items) {
    auto menu=CreatePopupMenu();
    for (auto& i:items) AppendMenuW(menu,i.id?MF_STRING:MF_SEPARATOR,i.id,i.label);
    return menu;
}
static HMENU editMenu() {
    auto menu=popup({{IDM_UNDO,L"&Undo\tCtrl+Z"},{IDM_REDO,L"&Redo\tCtrl+Y"},{0,nullptr},
        {IDM_COPY,L"Copy branch\tCtrl+C"},{IDM_PASTE,L"Paste branch\tCtrl+V"},
        {IDM_DEL,L"Delete\tDel"},{IDM_UP,L"Move up\tAlt+Up"},{IDM_DN,L"Move down\tAlt+Down"},
        {IDM_DUP,L"Duplicate\tCtrl+D"},{IDM_REM,L"Toggle Rem\tCtrl+R"},{0,nullptr}});
    auto ins=popup({{IDM_INS_COMMAND,L"Command...\tInsert"},{IDM_INS_GROUP,L"Group"},{IDM_INS_PARAM,L"Parameter"},
        {IDM_INS_CONDITION,L"Condition (sibling / OR)"},{IDM_NEST,L"Nested condition (AND)"},
        {IDM_INS_CONDITIONS,L"Condition block"},{IDM_INS_SELECT,L"Select"},{IDM_INS_SWITCH,L"Switch"},
        {IDM_INS_INCLUDE,L"Include"},{IDM_INS_CALL,L"CallScript"},{IDM_INS_RUN,L"RunScript"},{IDM_INS_RETURN,L"Return"},
        {IDM_INS_INITVARS,L"InitVariables"},{IDM_STEP,L"StepThru"},{0,nullptr},
        {IDM_INS_ONDEATH,L"OnDeath"},{IDM_ONABORT,L"OnAbortAnim"},{IDM_INS_ONPROD,L"OnProductionFinished"},
        {IDM_INS_ONDEST,L"OnDestinationReached"},{IDM_INS_ONJUMPSTART,L"OnJumpStart"},{IDM_INS_ONJUMPEND,L"OnJumpEnd"},
        {IDM_INS_ONJUMPSIG,L"OnJumpToSignaller"}});
    AppendMenuW(menu,MF_POPUP,(UINT_PTR)ins,L"&Insert");
    AppendMenuW(menu,MF_STRING,IDM_FOLLOW,L"Open linked script\tF4");
    AppendMenuW(menu,MF_STRING,IDM_REFS,L"Variable references\tShift+F3");
    AppendMenuW(menu,MF_STRING,IDM_EXPAND_CHILDREN,L"Expand branch\tCtrl+Right");
    AppendMenuW(menu,MF_STRING,IDM_COLLAPSE_CHILDREN,L"Collapse branch\tCtrl+Left");
    return menu;
}
static void menus(HWND h) {
    auto m=CreateMenu();
    auto files=popup({{IDM_NEW,L"&New\tCtrl+N"},{IDM_OPEN,L"&Open...\tCtrl+O"},{IDM_SAVE,L"&Save packed SCP\tCtrl+S"},
        {IDM_SAVEAS,L"Save packed &as...\tCtrl+Shift+S"},{IDM_EXPORT,L"Export XML copy..."},{0,nullptr},{IDM_EXIT,L"E&xit"}});
    auto tools=popup({{IDM_FIND,L"&Find...\tCtrl+F"},{IDM_PALETTE,L"Search palette\tCtrl+K"},
        {IDM_TIMERS,L"Timers...\tCtrl+T"},{IDM_BACK,L"Previous script\tAlt+Left"},{IDM_VALIDATE,L"Validate\tF7"},
        {IDM_CHANGES,L"Review changes..."},{0,nullptr},{IDM_EXPAND_ALL,L"Expand all\tCtrl+Shift+Right"},
        {IDM_COLLAPSE_ALL,L"Collapse all\tCtrl+Shift+Left"}});
    AppendMenuW(m,MF_POPUP,(UINT_PTR)files,L"&File");
    AppendMenuW(m,MF_POPUP,(UINT_PTR)editMenu(),L"&Edit");
    auto view=popup({{IDM_TREE,L"&Tree\tCtrl+1"},{IDM_BLOCKS,L"&Blocks\tCtrl+2"},
        {IDM_WIDE,L"Hide palette\tF8"},{0,nullptr},{IDM_FOCUS,L"Focus group / show all\tCtrl+Enter"},
        {IDM_OUTLINE,L"Mission outline"},{IDM_ZOOMIN,L"Zoom blocks in\tCtrl++"},
        {IDM_ZOOMOUT,L"Zoom blocks out\tCtrl+-"},{IDM_ZOOMRESET,L"Reset block zoom\tCtrl+0"}});
    AppendMenuW(m,MF_POPUP,(UINT_PTR)view,L"&View");
    AppendMenuW(m,MF_POPUP,(UINT_PTR)tools,L"&Tools");
    AppendMenuW(m,MF_POPUP,(UINT_PTR)popup({{IDM_ABOUT,L"About"}}),L"&Help");
    SetMenu(h,m);
    CheckMenuRadioItem(view,IDM_TREE,IDM_BLOCKS,IDM_TREE,MF_BYCOMMAND);
}
static void layout(App& a) {
    if (!a.hMain || !a.hStatus || IsIconic(a.hMain)) return;
    RECT rc{},bar{},st{};
    GetClientRect(a.hMain,&rc);
    SendMessageW(a.hTool,TB_AUTOSIZE,0,0);
    SendMessageW(a.hStatus,WM_SIZE,0,0);
    GetClientRect(a.hTool,&bar);
    GetClientRect(a.hStatus,&st);
    int w=rc.right,y=bar.bottom,height=std::max(1,(int)rc.bottom-y-(int)st.bottom);
    int gap=6, center=std::min(385,w*43/100);
    int leftMin=std::min(w/5,145),rightMin=std::min(w/3,225);
    int leftMax=std::max(leftMin,w-center-rightMin);
    a.leftWidth=a.hidePalette?0:std::clamp(a.preferredLeft,leftMin,leftMax);
    a.rightWidth=std::clamp(a.preferredRight,rightMin,std::max(rightMin,w-a.leftWidth-center));
    int x=a.leftWidth,r=w-a.rightWidth;
    for (HWND h:{a.hSearch,a.hPalette,a.hHelp}) ShowWindow(h,a.hidePalette?SW_HIDE:SW_SHOWNA);
    if (!a.hidePalette) {
        int help=std::min(108,height/3),search=std::max(26,a.lineHeight+6);
        MoveWindow(a.hSearch,3,y+3,x-gap,search,TRUE);
        MoveWindow(a.hPalette,0,y+search+7,x,std::max(1,height-help-search-7),TRUE);
        MoveWindow(a.hHelp,4,y+height-help+5,x-8,help-8,TRUE);
    }
    for (auto pane:{a.hTree,a.hBlocks}) MoveWindow(pane,x+gap,y,std::max(1,r-x-2*gap),height,TRUE);
    MoveWindow(a.hInsGroup,r,y,a.rightWidth,height,TRUE);
    placeInspector(a);
}
static LRESULT CALLBACK inspectorProc(HWND h,UINT m,WPARAM w,LPARAM l) {
    if (m==WM_COMMAND) return SendMessageW(GetParent(h),m,w,l);
    if (m==WM_VSCROLL || m==WM_MOUSEWHEEL) {
        auto& a=*g_app;
        if (m==WM_MOUSEWHEEL) a.inspectorScroll-=MulDiv(GET_WHEEL_DELTA_WPARAM(w),52,WHEEL_DELTA);
        else a.inspectorScroll=scrollPosition(h,SB_VERT,LOWORD(w),26);
        placeInspector(a);
        return 0;
    }
    return DefWindowProcW(h,m,w,l);
}
static void controls(App& a) {
    auto h=a.hMain;
    auto control=[&](HWND parent,const wchar_t* cls,const wchar_t* text,int id,DWORD style){
        auto c=CreateWindowExW(0,cls,text,WS_VISIBLE|WS_CHILD|style,0,0,0,0,parent,(HMENU)(INT_PTR)id,a.inst,nullptr);
        return c;
    };
    a.hTool=control(h,TOOLBARCLASSNAMEW,nullptr,0,TBSTYLE_FLAT|TBSTYLE_LIST|CCS_NODIVIDER|TBSTYLE_TOOLTIPS|TBSTYLE_WRAPABLE);
    SendMessageW(a.hTool,TB_BUTTONSTRUCTSIZE,sizeof(TBBUTTON),0);
    const MenuItem tools[]={{IDM_TREE,L"Tree"},{IDM_BLOCKS,L"Blocks"},{0,nullptr},
        {IDM_NEW,L"New"},{IDM_OPEN,L"Open"},{IDM_SAVE,L"Save"},{0,nullptr},
        {IDM_UNDO,L"Undo"},{IDM_REDO,L"Redo"},{IDM_DEL,L"Del"},{IDM_UP,L"Up"},{IDM_DN,L"Dn"},
        {IDM_DUP,L"Dup"},{IDM_REM,L"Rem"},{0,nullptr},{IDM_FIND,L"Find"},{IDM_TIMERS,L"Timers"},
        {IDM_VALIDATE,L"Validate"},{IDM_CHANGES,L"Changes"},{IDM_BACK,L"Back"}};
    for (auto& b:tools) {
        TBBUTTON button{};
        button.iBitmap=I_IMAGENONE;
        button.idCommand=b.id;
        button.fsState=TBSTATE_ENABLED;
        button.fsStyle=b.id?BTNS_SHOWTEXT:BTNS_SEP;
        if (b.id==IDM_TREE || b.id==IDM_BLOCKS) button.fsStyle|=BTNS_CHECKGROUP;
        if (b.id==IDM_TREE) button.fsState|=TBSTATE_CHECKED;
        button.iString=(INT_PTR)b.label;
        SendMessageW(a.hTool,TB_ADDBUTTONS,1,(LPARAM)&button);
    }
    a.hSearch=control(h,L"EDIT",L"",IDC_SEARCH,WS_TABSTOP|WS_BORDER|ES_AUTOHSCROLL);
    SendMessageW(a.hSearch,EM_SETCUEBANNER,TRUE,(LPARAM)L"Search commands (Ctrl+K)");
    DWORD tree=WS_BORDER|WS_TABSTOP|TVS_HASBUTTONS|TVS_LINESATROOT|TVS_SHOWSELALWAYS;
    a.hPalette=control(h,WC_TREEVIEWW,L"",IDC_PALETTE,tree);
    a.hHelp=control(h,L"EDIT",L"",0,ES_READONLY|ES_MULTILINE|WS_VSCROLL);
    a.hTree=control(h,WC_TREEVIEWW,L"",IDC_TREE,tree|TVS_HASLINES);
    a.hBlocks=CreateWindowExW(0,L"ScpEdBlocks",L"Mission blocks",WS_CHILD|WS_TABSTOP|WS_BORDER|WS_VSCROLL,
                              0,0,0,0,h,nullptr,a.inst,nullptr);
    auto p=a.hInsGroup=control(h,L"ScpEdInsGrp",L"",0,WS_CLIPSIBLINGS|WS_VSCROLL);
    auto label=[&](const wchar_t* text){return control(p,L"STATIC",text,-1,SS_NOPREFIX);};
    auto edit=[&](int id){return control(p,L"EDIT",L"",id,WS_TABSTOP|WS_BORDER|ES_AUTOHSCROLL);};
    auto combo=[&](int id){return control(p,WC_COMBOBOXW,L"",id,WS_TABSTOP|CBS_DROPDOWN|CBS_AUTOHSCROLL|WS_VSCROLL);};
    a.lblName=label(L"Command name"); a.cboName=combo(IDC_NAMECOMBO);
    a.lblLabel=label(L"Text / script path"); a.edLabel=edit(IDC_LABELEDIT);
    a.lblLifetime=label(L"Lifetime: runs (0 = keep)"); a.edLifetime=edit(IDC_LIFETIMEEDIT);
    a.chkRem=control(p,L"BUTTON",L"Commented out (Rem)",IDC_REMCHECK,BS_AUTOCHECKBOX|WS_TABSTOP);
    a.lblPName=label(L"Parameter name"); a.edPName=edit(IDC_PNAMEEDIT);
    a.lblType=label(L"Type"); a.cboType=combo(IDC_TYPECOMBO);
    a.lblValue=label(L"Value (quote literal strings)"); a.edValue=edit(IDC_VALUEEDIT);
    a.lblExpr=label(L"Condition expression");
    a.edExpr=control(p,L"EDIT",L"",IDC_EXPREDIT,WS_TABSTOP|WS_BORDER|ES_MULTILINE|ES_WANTRETURN|WS_VSCROLL);
    a.lblReturnType=label(L"Return type"); a.cboReturnType=combo(IDC_RETURNTYPECOMBO);
    a.lblComment=label(L"Comment"); a.edComment=edit(IDC_COMMENTEDIT);
    for (auto& group:catalog()) for (auto& cmd:group.cmds) if (cmd.kind==CmdInfo::Action)
        SendMessageW(a.cboName,CB_ADDSTRING,0,(LPARAM)App::u2w(cmd.name).c_str());
    for (auto cb:{a.cboType,a.cboReturnType}) for (auto type:{L"",L"Number",L"Numeric",L"Float",L"Boolean",L"Bool",L"bool",
            L"Logical",L"Logikai",L"String",L"VEC3",L"Vec3",L"vec3",L"VEC4",L"FRGB",L"FRGBA",L"ARGB",L"color",L"Array",L"Anim",L"All"})
        SendMessageW(cb,CB_ADDSTRING,0,(LPARAM)type);
    a.hStatus=control(h,STATUSCLASSNAMEW,L"",IDC_STATUS,SBARS_SIZEGRIP);
    setupFonts(a);
    palette(a);
    menus(h);
    layout(a);
}

static void setView(App& a,bool blocks) {
    if (!a.hBlocks) return;
    a.blockMode=blocks;
    int id=blocks?IDM_BLOCKS:IDM_TREE;
    SendMessageW(a.hTool,TB_CHECKBUTTON,id,TRUE);
    CheckMenuRadioItem(GetSubMenu(GetMenu(a.hMain),2),IDM_TREE,IDM_BLOCKS,id,MF_BYCOMMAND);
    ShowWindow(blocks?a.hTree:a.hBlocks,SW_HIDE);
    ShowWindow(blocks?a.hBlocks:a.hTree,SW_SHOW);
    if (blocks) {
        updateBlocks(a,true);
        status(a,"Click a value to edit it. Space folds a block. Ctrl+Enter focuses a group. Ctrl+wheel zooms.");
    } else if (a.sel) a.selectNode(a.sel);
    SetFocus(blocks?a.hBlocks:a.hTree);
}
static void action(App& a,int id) {
    if (a.dragging || a.paletteDrag || a.splitter) endDrag(a,false);
    a.flushFields();
    static const char* tags[]={"Commands","Parameter","Conditions","Condition","Select","Switch","Include",
        "CallScript","RunScript","Return","OnDeath","OnProductionFinished","OnDestinationReached","OnJumpStart",
        "OnJumpEnd","OnJumpToSignaller","InitVariables"};
    if (id>=IDM_INS_GROUP && id<=IDM_INS_INITVARS) { a.insertStructural(tags[id-IDM_INS_GROUP]); return; }
    switch(id) {
        case IDM_TREE: case IDM_BLOCKS: setView(a,id==IDM_BLOCKS); break;
        case IDM_WIDE:
            a.hidePalette=!a.hidePalette;
            CheckMenuItem(GetMenu(a.hMain),IDM_WIDE,MF_BYCOMMAND|(a.hidePalette?MF_CHECKED:MF_UNCHECKED));
            layout(a); SetFocus(a.blockMode?a.hBlocks:a.hTree); break;
        case IDM_FOCUS: case IDM_OUTLINE: case IDM_ZOOMIN: case IDM_ZOOMOUT: case IDM_ZOOMRESET:
            if (!a.blockMode) setView(a,true);
            blockCommand(a,id); break;
        case IDM_NEW: a.newDoc(); break;
        case IDM_OPEN: {
            std::string path;
            if (fileDialog(a,path,false) && a.load(path)) a.back.clear();
            break;
        }
        case IDM_SAVE: case IDM_SAVEPACKED: a.saveDialog(false); break;
        case IDM_SAVEAS: a.saveDialog(true); break;
        case IDM_EXPORT: a.saveDialog(true,true); break;
        case IDM_EXIT: PostMessageW(a.hMain,WM_CLOSE,0,0); break;
        case IDM_UNDO: case IDM_REDO: a.doUndo(id==IDM_REDO); break;
        case IDM_INS_COMMAND: pickCommand(a); break;
        case IDM_NEST: a.insertCondition(true); break;
        case IDM_ONABORT: a.insertStructural("OnAbortAnim"); break;
        case IDM_STEP: a.insertStructural("StepThru"); break;
        case IDM_DEL: a.deleteSel(); break;
        case IDM_DUP: a.duplicateSel(); break;
        case IDM_REM: a.toggleRem(); break;
        case IDM_UP: case IDM_DN: a.moveSel(id==IDM_UP?-1:1); break;
        case IDM_COPY: case IDM_PASTE: clipboardBranch(a,id==IDM_PASTE); break;
    case IDM_PALETTE:
        if (a.hidePalette) action(a,IDM_WIDE);
        SetFocus(a.hSearch); SendMessageW(a.hSearch,EM_SETSEL,0,-1); break;
        case IDM_EXPAND_ALL: case IDM_COLLAPSE_ALL: case IDM_EXPAND_CHILDREN: case IDM_COLLAPSE_CHILDREN:
            if (a.blockMode) {
                auto& b=*a.blocks;
                int i=id<=IDM_COLLAPSE_ALL?0:b.index(a.sel);
                if (i>=0 && i<(int)b.cards.size()) foldBlocks(a,b.cards[i].node,id==IDM_EXPAND_ALL || id==IDM_EXPAND_CHILDREN,true);
                break;
            }
            expand(a.hTree,id<=IDM_COLLAPSE_ALL?TreeView_GetRoot(a.hTree):TreeView_GetSelection(a.hTree),
                   id==IDM_EXPAND_ALL || id==IDM_EXPAND_CHILDREN); break;
        case IDM_FIND: case IDM_TIMERS: case IDM_REFS: find(a,id); break;
        case IDM_BACK: case IDM_FOLLOW: follow(a,id==IDM_BACK); break;
        case IDM_VALIDATE: {
            auto issues=validate(a,a.filePath,a.packed);
            if (issues.rows.empty()) MessageBoxW(a.hMain,L"No errors or warnings found.",L"Validate",MB_OK);
            else inspectRows(a,L"Validation - select an issue to navigate",issues.rows);
            break;
        }
        case IDM_CHANGES: { auto rows=changes(a); inspectRows(a,L"Changes since open or save",rows); break; }
        case IDM_ABOUT: MessageBoxW(a.hMain,L"Haegemonia Script Editor\nBlue: commands   Orange: conditions\nPurple: events   Green: linked scripts   Gray: Rem\nDrag to the middle of a group or the edge of a row.",L"About",MB_OK); break;
    }
}
static int divider(App& a,int x) {
    RECT rc{};
    GetClientRect(a.hMain,&rc);
    int r=rc.right-a.rightWidth;
    return !a.hidePalette && x>=a.leftWidth && x<a.leftWidth+6?1:x>=r-6 && x<r?2:0;
}
static LRESULT CALLBACK mainProc(HWND h,UINT msg,WPARAM w,LPARAM l) {
    auto& a=*g_app;
    switch (msg) {
    case WM_CREATE: a.hMain=h; controls(a); return 0;
    case WM_GETMINMAXINFO: {
        auto area=workArea(h);
        ((MINMAXINFO*)l)->ptMinTrackSize={std::min<LONG>(area.right-area.left,740),
                                         std::min<LONG>(area.bottom-area.top,445)};
        return 0;
    }
    case WM_SIZE: layout(a); return 0;
    case WM_LBUTTONDOWN:
        a.splitter=divider(a,GET_X_LPARAM(l));
        if (a.splitter) SetCapture(h);
        return 0;
    case WM_MOUSEMOVE: {
        POINT pt{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
        if (a.dragging || a.paletteDrag) dragTarget(a,pt);
        else if (a.splitter || divider(a,pt.x)) {
            SetCursor(LoadCursor(nullptr,IDC_SIZEWE));
            if (a.splitter) {
                RECT rc{}; GetClientRect(h,&rc);
                if (a.splitter==1) a.preferredLeft=std::min((int)pt.x,(int)rc.right-a.rightWidth-210);
                else a.preferredRight=rc.right-pt.x;
                layout(a);
                if (a.splitter==1) a.preferredLeft=a.leftWidth;
                else a.preferredRight=a.rightWidth;
            }
        }
        return 0;
    }
    case WM_LBUTTONUP: endDrag(a,true); return 0;
    case WM_CAPTURECHANGED: case WM_CANCELMODE: if (a.dragging || a.paletteDrag || a.splitter) endDrag(a,false); break;
    case WM_COMMAND:
        if (LOWORD(w)==IDC_SEARCH && HIWORD(w)==EN_CHANGE) palette(a);
        else if (LOWORD(w)>=IDC_NAMECOMBO && LOWORD(w)<=IDC_PNAMEEDIT) a.editField((HWND)l,HIWORD(w));
        else if (LOWORD(w)>=IDM_NEW) action(a,LOWORD(w));
        return 0;
    case WM_NOTIFY: {
        NMHDR* nm=(NMHDR*)l;
        if (nm->hwndFrom==a.hPalette) {
            if (nm->code==TVN_BEGINDRAG && a.blockMode) {
                auto item=(const CmdInfo*)((NMTREEVIEWW*)l)->itemNew.lParam;
                if (item && item->kind==CmdInfo::Action) {
                    a.paletteDrag=item->name;
                    SetCapture(h);
                    status(a,"Drop inside a group or above/below a command. Escape cancels.");
                }
                return 0;
            }
            if (nm->code==TVN_SELCHANGED || nm->code==NM_DBLCLK) {
                auto item=paletteItem(a);
                if (item && nm->code==NM_DBLCLK) insertItem(a,*item);
                else if (item) setW(a.hHelp,std::string(item->name)+"\r\n"+item->help+"\r\n"+item->params);
            }
        } else if (nm->hwndFrom==a.hTree && !a.updating) {
            if (nm->code==NM_CUSTOMDRAW) {
                auto draw=(NMTVCUSTOMDRAW*)l;
                if (draw->nmcd.dwDrawStage==CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
                if (draw->nmcd.dwDrawStage==CDDS_ITEMPREPAINT && !(draw->nmcd.uItemState&CDIS_SELECTED)) {
                    auto n=(Node*)draw->nmcd.lItemlParam;
                    if (n) draw->clrText=colorOf(n);
                }
            } else if (nm->code==TVN_SELCHANGED || nm->code==TVN_ITEMEXPANDED || nm->code==TVN_BEGINDRAG) {
                auto tv=(NMTREEVIEWW*)l;
                auto it=a.i2n.find(tv->itemNew.hItem);
                if (it==a.i2n.end()) break;
                auto n=it->second;
                if (nm->code==TVN_SELCHANGED) { a.flushFields(); a.sel=n; a.rebuildInspector(); }
                else if (nm->code==TVN_ITEMEXPANDED) n->expanded=(tv->itemNew.state&TVIS_EXPANDED)!=0;
                else if (n!=a.doc) { a.dragging=n; SetCapture(h); }
            } else if (nm->code==NM_DBLCLK && a.sel && scriptLink(a.sel->tag)) {
                PostMessageW(h,WM_COMMAND,IDM_FOLLOW,0); return TRUE;
            }
        }
        break;
    }
    case WM_CONTEXTMENU:
        if ((HWND)w==a.hTree || (HWND)w==a.hBlocks) {
            POINT pt{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
            if (l==-1) GetCursorPos(&pt);
            TVHITTESTINFO hit{}; hit.pt=pt; ScreenToClient(a.hTree,&hit.pt);
            auto item=TreeView_HitTest(a.hTree,&hit);
            if (!a.blockMode && item && l!=-1) TreeView_SelectItem(a.hTree,item);
            auto menu=editMenu();
            if (a.blockMode) AppendMenuW(menu,MF_STRING,IDM_FOCUS,L"Focus group / show all\tCtrl+Enter");
            AppendMenuW(menu,MF_STRING,IDM_EXPAND_ALL,L"Expand all");
            AppendMenuW(menu,MF_STRING,IDM_COLLAPSE_ALL,L"Collapse all");
            TrackPopupMenu(menu,TPM_RIGHTBUTTON,pt.x,pt.y,0,h,nullptr);
            DestroyMenu(menu);
            return 0;
        }
        break;
    case WM_CLOSE: if (a.canLeave()) DestroyWindow(h); return 0;
    case WM_DESTROY: DeleteObject(a.hFont); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h,msg,w,l);
}

App* createApp(HINSTANCE inst) {
    INITCOMMONCONTROLSEX icc={sizeof(icc),ICC_TREEVIEW_CLASSES|ICC_BAR_CLASSES|ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    auto a=new App();
    g_app=a;
    a->inst=inst;
    WNDCLASSW wc{};
    wc.hInstance=inst;
    wc.hCursor=LoadCursor(nullptr,IDC_ARROW);
    wc.hbrBackground=(HBRUSH)(COLOR_BTNFACE+1);
    wc.lpfnWndProc=inspectorProc;
    wc.lpszClassName=L"ScpEdInsGrp";
    RegisterClassW(&wc);
    wc.lpfnWndProc=blocksProc;
    wc.lpszClassName=L"ScpEdBlocks";
    wc.style=CS_DBLCLKS;
    RegisterClassW(&wc);
    wc.style=0;
    wc.lpfnWndProc=mainProc;
    wc.lpszClassName=L"ScpEdMain";
    RegisterClassW(&wc);
    if (!CreateWindowW(wc.lpszClassName,L"Haegemonia Script Editor",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
                      CW_USEDEFAULT,CW_USEDEFAULT,1440,900,nullptr,nullptr,inst,nullptr)) { delete a; return nullptr; }
    fitWindow(a->hMain,a->hMain,1440,900);
    ShowWindow(a->hMain,SW_SHOW);
    UpdateWindow(a->hMain);
    return a;
}
static bool shortcut(App& a,const MSG& m) {
    if (m.message!=WM_KEYDOWN && m.message!=WM_SYSKEYDOWN) return false;
    int k=(int)m.wParam;
    bool tree=m.hwnd==a.hTree || m.hwnd==a.hBlocks,ctrl=GetKeyState(VK_CONTROL)<0,shift=GetKeyState(VK_SHIFT)<0,alt=GetKeyState(VK_MENU)<0;
    int cmd=0;
    if (k==VK_ESCAPE && (a.dragging || a.paletteDrag || a.splitter)) { endDrag(a,false); return true; }
    if (ctrl && !alt) {
        switch (k) {
        case '1': cmd=IDM_TREE; break;
        case '2': cmd=IDM_BLOCKS; break;
        case '0': if (a.blockMode) cmd=IDM_ZOOMRESET; break;
        case VK_ADD: case VK_OEM_PLUS: if (a.blockMode) cmd=IDM_ZOOMIN; break;
        case VK_SUBTRACT: case VK_OEM_MINUS: if (a.blockMode) cmd=IDM_ZOOMOUT; break;
        case VK_RETURN: if (tree) cmd=IDM_FOCUS; break;
        case 'N': cmd=IDM_NEW; break;
        case 'O': cmd=IDM_OPEN; break;
        case 'S': cmd=shift?IDM_SAVEAS:IDM_SAVE; break;
        case 'F': cmd=IDM_FIND; break;
        case 'K': cmd=IDM_PALETTE; break;
        case 'T': cmd=IDM_TIMERS; break;
        case 'Z': cmd=shift?IDM_REDO:IDM_UNDO; break;
        case 'Y': cmd=IDM_REDO; break;
        case 'C': if (tree) cmd=IDM_COPY; break;
        case 'V': if (tree) cmd=IDM_PASTE; break;
        case 'D': if (tree) cmd=IDM_DUP; break;
        case 'R': if (tree) cmd=IDM_REM; break;
        case VK_RIGHT: if (tree) cmd=shift?IDM_EXPAND_ALL:IDM_EXPAND_CHILDREN; break;
        case VK_LEFT: if (tree) cmd=shift?IDM_COLLAPSE_ALL:IDM_COLLAPSE_CHILDREN; break;
        }
    } else if (alt) {
        if (k==VK_LEFT) cmd=IDM_BACK;
        if (tree && k==VK_UP) cmd=IDM_UP;
        if (tree && k==VK_DOWN) cmd=IDM_DN;
    } else if (k==VK_F6) cmd=a.blockMode?IDM_TREE:IDM_BLOCKS;
    else if (k==VK_F8) cmd=IDM_WIDE;
    else if (k==VK_F7) cmd=IDM_VALIDATE;
    else if (k==VK_F4 && tree) cmd=IDM_FOLLOW;
    else if (k==VK_F3) cmd=shift?IDM_REFS:IDM_FIND;
    else if (k==VK_INSERT && tree) cmd=IDM_INS_COMMAND;
    else if (k==VK_DELETE && tree) cmd=IDM_DEL;
    else if (k==VK_RETURN && (m.hwnd==a.hPalette || m.hwnd==a.hSearch)) {
        if (auto item=paletteItem(a)) insertItem(a,*item);
        return true;
    } else if (k==VK_F2 && m.hwnd==a.hTree && a.sel) {
        for (auto field:{a.cboName,a.edLabel,a.edPName,a.edExpr,a.edLifetime,a.edComment})
            if (IsWindowVisible(field)) { SetFocus(field); break; }
        return true;
    }
    if (cmd) action(a,cmd);
    return cmd!=0;
}
int runApp(App* app) {
    MSG m{};
    while (GetMessageW(&m,nullptr,0,0)>0) {
        if (shortcut(*app,m)) continue;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return (int)m.wParam;
}

void runUiTest(App* a) {
    bool ok=true;
    auto edit=[&](const char* name,HWND field,const wchar_t* value){
        Node* target=nullptr;
        walk(a->doc,[&](Node* n){ if (n->text==name) target=n; });
        if (!target) { ok=false; return; }
        a->selectNode(target);
        SetWindowTextW(field,value);
        TVITEMW item{};
        wchar_t text[256]{};
        item.hItem=a->n2i.at(target); item.mask=TVIF_TEXT; item.pszText=text; item.cchTextMax=256;
        if (!TreeView_GetItem(a->hTree,&item) || !wcsstr(text,value)) ok=false;
    };
    edit("SomeParam",a->edValue,L"42");
    edit("SomeParam",a->edValue,L"420");
    auto before=a->serialize();
    edit("TestCmd",a->edLifetime,L"3");
    auto after=a->serialize();
    a->doUndo(false);
    ok=ok && before!=after && a->serialize()==before;
    a->doUndo(true);
    ok=ok && a->serialize()==after;
    std::ofstream log(fs::temp_directory_path()/"scped_uitest.txt");
    log<<(ok?"RESULT: PASS":"RESULT: FAIL")<<'\n';
    PostQuitMessage(ok?0:1);
}
