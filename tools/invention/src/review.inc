struct Review {
    int command;
    fs::path folder;
    std::vector<Note> notes;
    int chosen=-1;
};
static INT_PTR CALLBACK reviewProc(HWND dialog,UINT msg,WPARAM wp,LPARAM lp) {
    auto data=reinterpret_cast<Review*>(GetWindowLongPtr(dialog,DWLP_USER));
    HWND list=GetDlgItem(dialog,102);
    if (msg==WM_INITDIALOG) {
        data=reinterpret_cast<Review*>(lp);
        SetWindowLongPtr(dialog,DWLP_USER,lp);
        int cmd=data->command;
        bool saving=cmd==Save || cmd==Export;
        set(dialog,cmd==Validate ? L"Validate inventions" : cmd==Changes ? L"Unsaved changes" : cmd==Export ? L"Review export" : L"Review changes before saving");
        ListView_SetExtendedListViewStyle(list,LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER|LVS_EX_LABELTIP);
        column(list,0,L"Action",px(78)); column(list,1,L"Invention ID",px(155));
        column(list,2,L"Field",px(145)); column(list,3,L"Details",px(375));
        int errors=0,warnings=0;
        for (int i=0;i<int(data->notes.size());++i) {
            auto& n=data->notes[i];
            errors+=n.kind==L"Error"; warnings+=n.kind==L"Warning";
            cell(list,i,0,n.kind,true);
            if (n.index>=0) cell(list,i,1,ui.catalog.rows[n.index].id());
            cell(list,i,2,n.key); cell(list,i,3,n.details);
        }
        Text info=unsaved(ui.catalog.changedCount());
        if (cmd!=Changes) info+=L"    /    "+to_wstring(errors)+L" errors    /    "+to_wstring(warnings)+L" warnings";
        if (saving) {
            info+=(cmd==Export ? L"\r\nCopy tables and local text to: " : L"\r\nSave tables and local text in: ")+data->folder.wstring();
            set(GetDlgItem(dialog,105),cmd==Save ?
                L"Back up the original Inventions folder first. Save replaces files without making a backup." :
                L"Share the complete folder. Each player clicks Register mod text table once.");
        }
        set(GetDlgItem(dialog,101),info);
        ShowWindow(GetDlgItem(dialog,IDOK),saving ? SW_SHOW : SW_HIDE);
        EnableWindow(GetDlgItem(dialog,IDOK),saving && errors==0);
        if (cmd==Export) set(GetDlgItem(dialog,IDOK),L"Export copy");
        if (!saving) set(GetDlgItem(dialog,IDCANCEL),L"Close");
        EnableWindow(GetDlgItem(dialog,104),FALSE);
        if (!data->notes.empty()) highlight(list,0);
        else set(GetDlgItem(dialog,103),cmd==Changes ? L"No changes." : L"No validation issues found.");
        return TRUE;
    }
    if (!data) return FALSE;
    if (msg==WM_NOTIFY && reinterpret_cast<NMHDR*>(lp)->hwndFrom==list) {
        auto lv=reinterpret_cast<NMLISTVIEW*>(lp);
        if (lv->hdr.code==LVN_ITEMCHANGED && (lv->uNewState&LVIS_SELECTED) && lv->iItem>=0) {
            data->chosen=lv->iItem;
            auto& note=data->notes[data->chosen];
            bool accessible=note.index>=0 && !ui.catalog.rows[note.index].removed;
            EnableWindow(GetDlgItem(dialog,104),accessible);
            Text detail=note.index<0 ? Text() : source(ui.catalog.rows[note.index])+L"\r\n";
            set(GetDlgItem(dialog,103),detail+note.details);
        } else if (lv->hdr.code==NM_DBLCLK && IsWindowEnabled(GetDlgItem(dialog,104))) EndDialog(dialog,104);
    }
    if (msg==WM_COMMAND && (LOWORD(wp)==104 || LOWORD(wp)==IDOK || LOWORD(wp)==IDCANCEL)) {
        EndDialog(dialog,LOWORD(wp)); return TRUE;
    }
    return FALSE;
}
static bool review(int command,const fs::path& destination) {
    auto& c=ui.catalog;
    Review data{command,destination.empty() ? c.folder : destination,c.review(command!=Validate,command!=Changes)};
    auto severity=[](const Note& n){ return n.kind==L"Error" ? 0 : n.kind==L"Warning" ? 2 : 1; };
    std::stable_sort(data.notes.begin(),data.notes.end(),[&](auto& a,auto& b){return severity(a)<severity(b);});
    auto result=DialogBoxParam(ui.instance,MAKEINTRESOURCE(100),ui.window,reviewProc,LPARAM(&data));
    if (result==-1) throw Text(L"Cannot create the review window.");
    if (result==104 && data.chosen>=0) {
        auto& note=data.notes[data.chosen];
        visit(note.index,true,note.key);
    }
    return result==IDOK;
}
