/* Steam Options. The seven native Graphics field IDs remain reserved;
   larger IDs reuse the popup's normal clear, open, select and close path. */
enum { GM_WINDOW, GM_SYNC, GM_MASTER, GM_AA, GM_FILTER, GM_SHADOWS, GM_AO,
       GM_REFLECTIONS, GM_BLOOM, GM_ATMOSPHERE, GM_GEOMETRY, GM_COUNT };
enum { GM_FIRST=8, GM_Y=148, GM_STEP=28 };
typedef struct {
    const char *caption,*key;
    int initial,count;
    const char *choices[5];
} GraphicsField;
static const GraphicsField graphics_fields[GM_COUNT]={
    {"Window","BorderlessWindow",1,3,{"Default fullscreen","Borderless fullscreen","Borderless native"}},
    {"Frame sync","SyncMode",0,3,{"Off","VSync","VRR support"}},
    {"Advanced rendering","GraphicsEnhancementsEnabled",1,2,{"Off","On"}},
    {"Antialiasing","AntiAliasingEnabled",2,3,{"Off","2x MSAA","4x MSAA"}},
    {"Anisotropic filtering","AnisotropicFiltering",4,5,{"Default","x2","x4","x8","x16"}},
    {"Shadows","SelfShadows",1,2,{"Off","On"}},
    {"Ambient occlusion","AmbientOcclusion",1,2,{"Off","On"}},
    {"Reflections","ReflectionsEnabled",1,2,{"Off","On"}},
    {"Bloom","BloomEnabled",1,2,{"Off","On"}},
    {"Planet atmospheres","AtmosphereMode",1,2,{"Default","Fresnel scattering"}},
    {"Planet geometry","PlanetTessellation",2,3,{"Default","Medium","High"}}
};
static int graphics_values[GM_COUNT],graphics_initialized,graphics_error;

/* The 1.07 Prism text queue takes Windows-1251 bytes, independent of the
   desktop locale. Convert once. Keep field IDs, INI keys and values shared. */
enum { GM_RESTART=GM_COUNT, GM_ERROR };
static char graphics_ru[GM_ERROR+1][6][64];
static void graphics_russian(void) {
    static const wchar_t *const labels[][6]={
        [GM_WINDOW]={L"Режим экрана",L"Полный экран",L"Без рамки",L"Без рамки 1:1"},
        [GM_SYNC]={L"Синхронизация",L"Выкл.",NULL,L"Поддержка VRR"},
        [GM_MASTER]={L"Улучшенный рендеринг",L"Выкл.",L"Вкл."},
        [GM_AA]={L"Сглаживание",L"Выкл."},
        [GM_FILTER]={L"Анизотропия",L"Стандартная"},
        [GM_SHADOWS]={L"Тени",L"Выкл.",L"Вкл."},
        [GM_AO]={L"Затенение AO",L"Выкл.",L"Вкл."},
        [GM_REFLECTIONS]={L"Отражения",L"Выкл.",L"Вкл."},
        [GM_BLOOM]={L"Свечение",L"Выкл.",L"Вкл."},
        [GM_ATMOSPHERE]={L"Атмосферы",L"Стандартные",L"Рассеивание по Френелю"},
        [GM_GEOMETRY]={L"Детали планет",L"Стандартные",L"Средние",L"Высокие"},
        [GM_RESTART]={L"Требуется перезапуск"},
        [GM_ERROR]={L"Ошибка записи INI"}
    };
    for (unsigned i=0;i<ARRAYSIZE(labels);i++)
        for (unsigned j=0;j<ARRAYSIZE(labels[i]);j++)
            if (labels[i][j]) WideCharToMultiByte(1251,0,labels[i][j],-1,graphics_ru[i][j],sizeof(graphics_ru[i][j]),NULL,NULL);
}

static const char *graphics_string(int index,int choice) {
    const char *ru=graphics_ru[index][choice+1];
    if ((g_ru107 || g_disc) && *ru) return ru;
    if (index==GM_RESTART) return "Restart required";
    if (index==GM_ERROR) return "INI save failed";
    return choice<0 ? graphics_fields[index].caption : graphics_fields[index].choices[choice];
}

static int graphics_index(int row) {
    return row>=GM_FIRST && row<GM_FIRST+GM_COUNT ? row-GM_FIRST : -1;
}
static int graphics_current(void) { return graphics_values[graphics_index(settings_row)]; }
static int graphics_locked(int index) { return index>GM_MASTER && !graphics_values[GM_MASTER]; }
static int graphics_window(void) { return borderless_enabled ? 1+border_native : 0; }

static void graphics_init(void) {
    if (graphics_initialized) return;
    if (g_ru107 || g_disc) graphics_russian();
    graphics_initialized=1;
    for (int i=0;i<GM_COUNT;i++) {
        const GraphicsField *f=&graphics_fields[i];
        int n;
        switch (i) {
        case GM_WINDOW: n=graphics_window(); break;
        case GM_SYNC: n=sync_mode; break;
        case GM_AA: n=fx.msaa_samples/2; break;
        case GM_FILTER:
            n=GetPrivateProfileIntA("Graphics",f->key,16,g_cfg_path);
            n=n<2 ? 0 : n<4 ? 1 : n<8 ? 2 : n<16 ? 3 : 4;
            break;
        case GM_GEOMETRY: n=planet_limit ? planet_limit-1 : 0; break;
        default: n=GetPrivateProfileIntA("Graphics",f->key,f->initial,g_cfg_path)==1; break;
        }
        graphics_values[i]=n;
    }
}

static int graphics_write(const char *key,int n) {
    char value[16];
    snprintf(value,sizeof(value),"%d",n);
    return WritePrivateProfileStringA("Graphics",key,value,g_cfg_path);
}

static int graphics_save(int index,int choice) {
    if (index<0 || index>=GM_COUNT || choice<0 || choice>=graphics_fields[index].count) return 0;
    int value=choice;
    switch (index) {
    case GM_WINDOW:
        if (!graphics_write("BorderlessNativeSize",choice==2)) return 0;
        value=choice!=0;
        break;
    case GM_AA:
        if (choice && !graphics_write("AntiAliasingQuality",choice)) return 0;
        value=choice!=0;
        break;
    case GM_FILTER: value=choice ? 1<<choice : 0; break;
    case GM_GEOMETRY: value=choice ? choice+1 : 0; break;
    }
    if (!graphics_write(graphics_fields[index].key,value)) return 0;
    graphics_values[index]=choice;
    if (index>=GM_MASTER) fx_reload=1;
    return 1;
}

static void __thiscall graphics_defaults(void *config) {
    void (__thiscall *reset)(void*)=(void*)HGA(0x733cf7,0x7287f3,0x72fbf7);
    reset(config);
    if (!graphics_initialized) return;
    graphics_error=0;
    for (int i=0;i<GM_COUNT;i++)
        if (!graphics_save(i,graphics_fields[i].initial)) graphics_error=1;
}

static int graphics_hover(void) {
    float x=*(float*)(g_exe+MOUSE_RVA)-g_pick_shift,y=*(float*)(g_exe+MOUSE_RVA+4);
    if (!(x>=OPTIONS_LEFT && x<760 && y>=135 && y<442)) return -1;
    return (int)(y-135)/GM_STEP;
}

static float graphics_list_y(int index,int count) {
    int y=GM_Y+index*GM_STEP, height=count*SETTINGS_PITCH;
    return y+19+height>519 ? y-19-height : y+19;
}

/* Use the existing popup font even when the list is closed. */
static void graphics_label(const char *text,int x,int y,int width) {
    SettingsItem item={.owner=settings_popup};
    settings_make(&item.text,text);
    settings_caption=text;
    settings_label(&item,x+g_pick_shift-SETTINGS_INSET,y,width+2*SETTINGS_INSET);
    settings_caption=NULL;
    settings_drop(&item.text);
}

__attribute__((noinline,force_align_arg_pointer))
static void graphics_draw(void) {
    if (IsBadReadPtr(settings_popup,0x90) || !settings_owner(settings_popup)) return;
    DWORD *color=(DWORD*)(*(BYTE**)(g_exe+TEXT_RVA)+0x14),saved=*color;
    int hot=settings_popup[0x80] ? -1 : graphics_hover();
    for (int i=0;i<GM_COUNT;i++) {
        int y=GM_Y+i*GM_STEP,locked=graphics_locked(i);
        *color=locked ? 0xff777e89 : hot==i ? 0xffffffff : 0xffc8c8ff;
        settings_measure_cap=!i;
        graphics_label(graphics_string(i,-1),OPTIONS_LEFT,y,144);
        settings_measure_cap=0;
        *color=locked ? 0xff777e89 : hot==i ? 0xff84e6ff : 0xff8296e6;
        graphics_label(graphics_string(i,graphics_values[i]),OPTIONS_VALUE,y,194);
    }
    if (graphics_error || graphics_values[GM_WINDOW]!=graphics_window() ||
        graphics_values[GM_SYNC]!=(int)sync_mode) {
        *color=graphics_error ? 0xffffa693 : 0xffffba78;
        graphics_label(graphics_string(graphics_error ? GM_ERROR : GM_RESTART,-1),OPTIONS_LEFT,509,340);
    }
    *color=saved;
}

/* 536A0F passes the live Text widget to the common draw setup. */
static void __thiscall graphics_text_begin(BYTE *widget) {
    void (__thiscall *begin)(BYTE*)=(void*)HGA(0x504948,0x502c96,0x5041f8);
    begin(widget);
    if (widget==graphics_anchor && graphics_layout && *(DWORD*)(widget+0x14)==graphics_parent) graphics_draw();
}

static void __thiscall graphics_click(BYTE *screen,int field) {
    void (__thiscall *open)(BYTE*,int)=(void*)HGA(0x73cf14,0x73199f,0x738e14);
    if (field==2 && graphics_layout) {
        int index=graphics_hover();
        if (!graphics_anchor || index<0 || graphics_locked(index) || *(BYTE**)(screen+0x1b4)!=settings_popup) return;
        field=GM_FIRST+index;
    }
    open(screen,field);
}

/* 73CF14 has already destroyed the previous items and cleared both
   vectors. Append with the same game allocator, constructor and flag as
   73D2C3..73D3DA. The next native clear owns these strings and items. */
__attribute__((used,noinline,force_align_arg_pointer))
static void __thiscall settings_show(BYTE *popup,float x,float y) {
    void (__thiscall *open)(BYTE*,float,float)=(void*)HGA(0x526ce8,0x5244ae,0x525478);
    int index=graphics_index(settings_row);
    if (index>=0 && settings_owner(popup)) {
        SettingsItem *(__cdecl *allocate)(size_t)=(void*)HGA(0xabdc5e,0xaaa52e,0xab8f8e);
        void (__thiscall *construct)(SettingsItem*,const char*,BYTE*,DWORD)=(void*)HGA(0x529c29,0x5273bc,0x5283b9);
        void (__thiscall *append)(BYTE*,SettingsItem**,SettingsItem**)=(void*)HGA(0x501f40,0x6d97a0,0x6e09e0);
        void (__thiscall *flags)(BYTE*,BYTE*,int,BYTE*)=(void*)HGA(0x52a760,0x527ee0,0x5294a0);
        const GraphicsField *f=&graphics_fields[index];
        for (int i=0;i<f->count;i++) {
            SettingsItem *item=allocate(sizeof(*item));
            if (!item) break;
            const char *text;
            settings_make(&text,graphics_string(index,i));
            construct(item,text,popup,0);
            append(popup+0xa0,*(SettingsItem***)(popup+0xa8),&item);
            BYTE disabled=0;
            flags(popup+0xb0,*(BYTE**)(popup+0xb8),1,&disabled);
        }
    }
    open(popup,x,y);
}

static void __thiscall graphics_select(BYTE *screen,int page,int field,int choice,int apply) {
    void (__thiscall *select)(BYTE*,int,int,int,int)=(void*)HGA(0x73b65d,0x730118,0x73755d);
    int index=graphics_index(field);
    if (index<0) { select(screen,page,field,choice,apply); return; }
    if (page!=1 || field!=settings_row || *(BYTE**)(screen+0x1b4)!=settings_popup ||
        graphics_locked(index) || choice<0 || choice>=graphics_fields[index].count) return;
    graphics_error=!graphics_save(index,choice);
    if (graphics_error) log_line("Graphics: cannot save hghook.ini\n");
}

static void graphics_bind(void) {
    BYTE *method=(BYTE*)HGA(0x73a8e5,0x72f3b2,0x7367e5);
    DWORD old,tmp;
    if (memcmp(method-3,HGA("\xc7\x42\x24\x14\xcf\x73\x00","\xc7\x41\x24\x9f\x19\x73\x00","\xc7\x42\x24\x14\x8e\x73\x00"),7) ||
        !VirtualProtect(method,4,PAGE_EXECUTE_READWRITE,&old)) return;
    *(DWORD*)method=(DWORD)graphics_click;
    FlushInstructionCache(GetCurrentProcess(),method,4);
    VirtualProtect(method,4,old,&tmp);
    graphics_installed=1;
    log_line("Graphics: eleven Fix controls installed\n");
}
