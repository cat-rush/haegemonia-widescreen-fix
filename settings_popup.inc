/* LOI Options.inf: all settings share ThePopUp. Preserve Prism's
   item order, flags, native selection callback and close handling. */
enum { OPTIONS_LEFT=408, OPTIONS_VALUE=560, OPTIONS_TOP=113, OPTIONS_STEP=40, OPTIONS_POPUP=OPTIONS_TOP+31,
       SETTINGS_PITCH=20, LIST_WIDTH=140, SETTINGS_INSET=12, GRID_COLS=3, GRID_ROWS=10, GRID_CELL=116,
       GRID_HEAD=28, GRID_WIDTH=GRID_COLS*GRID_CELL, GRID_HEIGHT=GRID_HEAD+GRID_ROWS*SETTINGS_PITCH };
typedef struct { const char *text; DWORD image; BYTE *owner; DWORD data; } SettingsItem;
static BYTE *settings_popup;
static DWORD settings_parent;
static int settings_row __attribute__((used));
static int grid_index[GRID_COLS][GRID_ROWS];
static int graphics_installed,graphics_layout;
static BYTE *graphics_anchor;
static DWORD graphics_parent;
static void graphics_init(void);
static void (__thiscall *settings_make)(const char**,const char*)=(void*)0x58aa46;
static void (__thiscall *settings_drop)(const char**)=(void*)0x58a998;
static DWORD settings_general_ret __attribute__((used))=0x73e84d;
static DWORD settings_click_ret __attribute__((used))=0x527f70;
static DWORD settings_hover_end __attribute__((used))=0x529740;
static DWORD settings_ignore __attribute__((used))=0x5290e9;

/* Stock Options.inf uses three-digit coordinates. Move each row's input
   strip with the artwork, keeping the read size and line lengths intact. */
static void settings_position(char *coords,int x,int y) {
    char pair[8];
    if (snprintf(pair,sizeof(pair),"%03d,%03d",x,y)==7) memcpy(coords,pair,7);
}

static void settings_align_options(char *data,DWORD size) {
    char *copy=malloc(size+1);
    if (!copy) return;
    memcpy(copy,data,size);
    copy[size]=0;
    if (strstr(copy,"Model=gfx/interface/MainMenu/options.BMOD") && strstr(copy,"[ThePopUp]")) {
        /* Reuse the second native button as a single Graphics page strip.
           Its old filter caption and value are outside the viewport. */
        int second=0,field=0,sound=0,slider=0,reset=0;
        char *button=strstr(copy,"[GfxText2Button]"),*strip=button ? strstr(button," TwoDArea=305,221,500,30") : NULL;
        char *end=button ? strchr(button,'}') : NULL;
        graphics_layout=graphics_installed && strip && end && strip<end;
        char *next;
        for (char *p=copy;p;p=next) {
            next=strpbrk(p,"\r\n");
            if (next) *next++=0;
            p+=strspn(p," \t");
            if (*p=='[' || *p=='}') {
                field=!strncmp(p,"[GfxText",8) ? 2 : !strncmp(p,"[GameText",9);
                second=graphics_layout && !strncmp(p,"[GfxText2",9);
                sound=!strncmp(p,"[SoundText",10);
                slider=!strncmp(p,"[ScrollBar",10) && p[10]>='2' && p[10]<='4';
                reset=!strcmp(p,"[DefaultsText]") || !strcmp(p,"[DefaultsButton]");
                continue;
            }
            if (!(field || sound || slider || reset)) continue;
            char *out=data+(p-copy);
            /* The translated caption is longer than #iDEFAULTS#. Borrow
               leading whitespace on this line without changing file size. */
            if (reset && g_russian_settings && !strcmp(p,"Text=\"#iDEFAULTS#\"")) {
                char caption[48];
                int n=WideCharToMultiByte(1251,0,L"Text=\"Настройки по умолчанию\"",-1,caption,sizeof(caption),NULL,NULL)-1;
                size_t len=strlen(p);
                while (out>data && (out[-1]==' ' || out[-1]=='\t')) { out--; len++; }
                if (n>0 && (size_t)n<=len) memcpy(out+len-n,caption,n);
            }
            if ((field || sound) && !strcmp(p,"Align=ALIGN_RIGHT")) memcpy(out,"Align=ALIGN_LEFT ",17);
            if (reset && !strcmp(p,"Align=ALIGN_CENTER")) memcpy(out,"Align=ALIGN_LEFT  ",18);
            if (field && !strncmp(p,"Text=\"#i",8)) {
                char *colon=strstr(p,"#:\"");
                if (colon) memcpy(out+(colon-p)+1,"\" ",2);
            }
            int pos=!strncmp(p,"Pos=",4) ? 4 : !strncmp(p,"TwoDArea=",9) ? 9 : 0;
            int x,y;
            if (!pos || strspn(p+pos,"0123456789")!=3 || p[pos+3]!=',' ||
                strspn(p+pos+4,"0123456789")!=3 || sscanf(p+pos,"%d,%d",&x,&y)!=2) continue;
            if (reset && x==482 && y==477) {
                settings_position(out+pos,OPTIONS_LEFT,y);
                if (g_russian_settings && !strncmp(p+pos+7,",197,29",7)) memcpy(out+pos+8,"352",3);
            }
            if (slider && (x==542 || x==579 || x==711) && (y==263 || y==303 || y==343)) {
                /* Center the 18-unit track on the text ink, seven units below the origin. */
                settings_position(out+pos,OPTIONS_VALUE+x-542,OPTIONS_TOP-2+y-263);
            }
            if (!field && !sound) continue;
            if (second && pos==9 && y==221) {
                if (p==strip+1)
                    memcpy(out-1,"TwoDArea=408,135,352,307",24);
                else settings_position(out+pos,x,999);
                continue;
            }
            int dy=y-(sound ? 261 : 181);
            if (dy<0 || dy>200 || dy%OPTIONS_STEP) continue;
            if (x==(sound ? 230 : 305) && !strncmp(p+pos+7,",300,30",7)) {
                settings_position(out+pos,OPTIONS_LEFT,OPTIONS_TOP+dy);
                memcpy(out+pos+8,"142",3);
            } else if (field && x==305 && !strncmp(p+pos+7,",500,30",7)) {
                settings_position(out+pos,OPTIONS_LEFT,OPTIONS_TOP+dy);
                memcpy(out+pos+8,"352",3);
                if (graphics_layout && field==2 && !dy) memcpy(out+pos+12,"21",2);
            } else if (field && x==615) settings_position(out+pos,OPTIONS_VALUE,OPTIONS_TOP+dy);
        }
        log_line("Options: shared Graphics, Sound and General layout\n");
    }
    free(copy);
}

/* The two 768-line laptop modes are nominal 16:9. */
static int settings_columns(void) {
    int rows[GRID_COLS]={0};
    memset(grid_index,0xff,sizeof(grid_index));
    for (int i=0;i<ARRAYSIZE(popular_modes);i++) {
        WsMode m=popular_modes[i];
        int col=m.w*3==m.h*4 ? 0 : m.w*10==m.h*16 ? 2 : 1;
        if (rows[col]>=GRID_ROWS) return 0;
        grid_index[col][rows[col]++]=i;
    }
    return 1;
}

/* 73ACE4 is the unique lookup of ThePopUp (stored at options+1B4h).
   Only compare the saved identity against an incoming live widget. */
static BYTE *__thiscall settings_lookup(void *config,DWORD name) {
    BYTE *(__thiscall *lookup)(void*,DWORD)=(void*)HGA(0x54f4ee,0x54bd93,0x54d87e);
    BYTE *popup=lookup(config,name);
    settings_popup=popup;
    settings_row=0;
    settings_parent=popup ? *(DWORD*)(popup+0x14) : 0;
    graphics_anchor=NULL;
    if (graphics_layout && popup) {
        const char *key;
        settings_make(&key,"GfxText1Value");
        graphics_anchor=lookup(config,(DWORD)key); /* lookup consumes its string */
        graphics_parent=graphics_anchor ? *(DWORD*)(graphics_anchor+0x14) : 0;
        graphics_init();
    }
    return popup;
}

static int settings_owner(BYTE *popup) {
    return popup && popup==settings_popup && *(DWORD*)popup==HGA(0xb31a14,0xb1c9f4,0xb2b9f4) &&
           *(DWORD*)(popup+0x14)==settings_parent;
}

static int settings_table(BYTE *popup) {
    if (!settings_owner(popup)) return 0;
    SettingsItem **items=*(SettingsItem***)(popup+0xa4);
    return items && *(SettingsItem***)(popup+0xa8)==items+ARRAYSIZE(popular_modes) &&
           items[0] && items[0]->text && !strncmp(items[0]->text,"800x600",7);
}

/* Both Options openers take the one-based field number at [EBP+8]. Keep
   Graphics positive and General negative. Tail-call Open with ECX and its
   two stack arguments untouched; don't retain the Options screen pointer. */
static void __thiscall settings_show(BYTE *popup,float x,float y);
__attribute__((naked)) static void settings_open(void) {
    __asm__("movl (%esp),%eax; cmpl _settings_general_ret,%eax; movl 8(%ebp),%eax; jne 1f; "
            "negl %eax; 1: movl %eax,_settings_row; jmp _settings_show");
}

static int graphics_index(int row);
static int graphics_current(void);
static float graphics_list_y(int index,int count);
static int settings_list_width(void) { return graphics_index(settings_row)>=0 ? 192 : LIST_WIDTH; }

static int settings_list_count(BYTE *popup) {
    if (!settings_owner(popup) || !(graphics_index(settings_row)>=0 || (settings_row>=2 && settings_row<=7) ||
                                    (settings_row<=-1 && settings_row>=-5))) return 0;
    SettingsItem **items=*(SettingsItem***)(popup+0xa4),**end=*(SettingsItem***)(popup+0xa8);
    if (!items || end<=items || end-items>GRID_ROWS) return 0;
    for (SettingsItem **p=items;p<end;p++)
        if (!*p || (*p)->owner!=popup || !(*p)->text || (*p)->image) return 0;
    return (int)(end-items);
}

/* Field offsets used by the native page refreshes at 746474 and 746550. */
static int settings_current(void) {
    if (graphics_index(settings_row)>=0) return graphics_current();
    static const BYTE general[]={0x14,0x18,0x1c,0x24,0x28};
    BYTE *cfg=*(BYTE**)(g_exe+HGA(0x8681f0,0x8518dc,0x860c1c));
    if (!cfg) return -1;
    int offset=settings_row<0 ? general[-settings_row-1] : 0x34+4*(settings_row-2);
    return *(int*)(cfg+offset);
}

/* Render and input strips must agree, even when the click was over the
   caption instead of the value. Options.inf displays GfxText7 in slot 6. */
static int settings_place(BYTE *popup) {
    if (settings_table(popup)) {
        *(float*)(popup+0x7c)=GRID_WIDTH;
        *(float*)(popup+0x88)=570.f-GRID_WIDTH*.5f+g_pick_shift;
        *(float*)(popup+0x8c)=OPTIONS_POPUP;
    } else {
        int count=settings_list_count(popup),index=graphics_index(settings_row);
        if (!count) return 0;
        int slot=settings_row==7 ? 6 : abs(settings_row);
        *(float*)(popup+0x7c)=settings_list_width();
        *(float*)(popup+0x88)=OPTIONS_VALUE-SETTINGS_INSET+g_pick_shift;
        *(float*)(popup+0x8c)=index>=0 ? graphics_list_y(index,count) : OPTIONS_POPUP+OPTIONS_STEP*(slot-1);
    }
    return 1;
}

static int __thiscall settings_height(BYTE *popup) {
    int (__thiscall *height)(BYTE*)=(void*)HGA(0x525cd9,0x5234bb,0x524469);
    return settings_table(popup) ? GRID_HEIGHT : height(popup);
}

static void __thiscall settings_width(BYTE *popup) {
    void (__thiscall *width)(BYTE*)=(void*)HGA(0x525bf5,0x5233db,0x524385);
    width(popup);
    if (popup[0x80]) settings_place(popup);
}

static int settings_cell(float x,float y) {
    if (x<0 || x>=GRID_WIDTH || y<GRID_HEAD || y>=GRID_HEIGHT) return -1;
    return grid_index[(int)x/GRID_CELL][(int)(y-GRID_HEAD)/SETTINGS_PITCH];
}

/* Both input sites already tested the left/right and top bounds. Recheck
   the complete cell on click so a stale hover cannot select another row. */
__attribute__((used,noinline,force_align_arg_pointer))
static int settings_event(BYTE *popup,int x,int y,int click) {
    if (!settings_table(popup)) return settings_height(popup);
    float dy=y-*(float*)(popup+0x8c);
    int i=settings_cell(x-*(float*)(popup+0x88),dy);
    if (i>=0 && (*(BYTE**)(popup+0xb4))[i]) i=-1;
    *(int*)(popup+0x9c)=i;
    if (!click) return -1; /* handled, bypass the one-dimensional hover loop */
    if (dy<GRID_HEIGHT && i<0) return -2; /* ignore header and empty cells */
    if (i>=0) requested_mode=popular_modes[i];
    return GRID_HEIGHT;
}

/* At these two calls, EBP belongs to 527752. Return the native height or
   rejoin after the handled event, consuming only our own return address. */
__attribute__((naked)) static void settings_input(void) {
    __asm__ volatile(
        "movl (%esp),%eax; cmpl _settings_click_ret,%eax; sete %al; movzbl %al,%eax\n"
        "pushl %eax; pushl 0x18(%ebp); pushl 0x14(%ebp); pushl %ecx\n"
        "call _settings_event; addl $16,%esp\n"
        "cmpl $-1,%eax; jne 1f; movl _settings_hover_end,%edx; movl %edx,(%esp); ret\n"
        "1: cmpl $-2,%eax; jne 2f; movl _settings_ignore,%edx; movl %edx,(%esp)\n"
        "2: ret\n");
}

static void settings_rect(float x,float y,float w,float h,DWORD color) {
    void (__cdecl *rect)(float*,float*,DWORD)=(void*)(g_disc?0x440106:0x43ff26);
    float origin[]={x,y},size[]={w,h};
    if (g_ru107) {
        void (__fastcall *rect107)(float*,float*,DWORD)=(void*)0x440228;
        rect107(origin,size,color);
    } else rect(origin,size,color);
}

static void (__thiscall *settings_text)(SettingsItem*,float,float,int)=(void*)0x52a0e0;
static float settings_left,settings_center_y,settings_limit,settings_cap_y=.5f;
static int settings_measure_cap;

/* A CHR cell can include arbitrary padding above and below the cap line.
   Measure the first capital or header digit once per atlas. Use the same
   baseline for the whole list, independent of lowercase descenders. */
static float settings_ink_center(const float *v,int fl) {
    static const GUID key={0x3961a352,0xc37d,0x4f79,{0xab,0x62,0x86,0x93,0x2f,0xa5,0xf7,0x29}};
    IDirect3DDevice8 *dev=g_d3d8dev;
    IDirect3DBaseTexture8 *base=NULL;
    if (!dev || FAILED(IDirect3DDevice8_GetTexture(dev,0,&base)) || !base) return .5f;
    IDirect3DTexture8 *tex=(IDirect3DTexture8*)base;
    D3DSURFACE_DESC d;
    float mid=.5f;
    DWORD bytes=sizeof(mid);
    if (IDirect3DBaseTexture8_GetType(base)!=D3DRTYPE_TEXTURE ||
        SUCCEEDED(IDirect3DTexture8_GetPrivateData(tex,&key,&mid,&bytes))) goto done;
    if (FAILED(IDirect3DTexture8_GetLevelDesc(tex,0,&d)) || d.Format!=D3DFMT_A8R8G8B8) goto cache;
    float u0=v[5],u1=v[fl+5],v0=v[6],v1=v[2*fl+6];
    if (!(u0>=0 && u0<u1 && u1<=1 && v0>=0 && v0<v1 && v1<=1)) goto cache;
    int left=(int)(u0*d.Width+.5f),right=(int)(u1*d.Width+.5f);
    int top=(int)(v0*d.Height+.5f),bottom=(int)(v1*d.Height+.5f);
    D3DLOCKED_RECT lock;
    if (FAILED(IDirect3DTexture8_LockRect(tex,0,&lock,NULL,D3DLOCK_READONLY))) goto cache;
    int lo=bottom,hi=top;
    if (lock.pBits && lock.Pitch>=right*4) {
        for (int y=top;y<bottom;y++) {
            const BYTE *row=(const BYTE*)lock.pBits+y*lock.Pitch;
            for (int x=left;x<right;x++) if (row[4*x+3]>=96) {
                lo=min(lo,y); hi=y+1;
                break;
            }
        }
    }
    IDirect3DTexture8_UnlockRect(tex,0);
    if (hi>lo) mid=((lo+hi)*.5f-v0*d.Height)/((v1-v0)*d.Height);
cache:
    IDirect3DTexture8_SetPrivateData(tex,&key,&mid,sizeof(mid),0);
done:
    IDirect3DBaseTexture8_Release(base);
    return mid;
}

/* The Fix supplies single-byte plain text here. Each visible glyph is one
   quad; spaces may advance without a quad. Break at the most even word
   boundary in an overflowing caption, keeping the original glyph size. */
static const char *settings_caption;
static DWORD settings_wrap_at(const char *text,DWORD count) {
    size_t len=strlen(text),spaces=0;
    for (size_t i=0;i<len;i++) spaces+=text[i]==' ';
    if (count!=4*len && count!=4*(len-spaces)) return 0;
    DWORD split=0,at=0;
    for (size_t i=0;i<len;i++) {
        if (text[i]!=' ' || count==4*len) at+=4;
        if (text[i]==' ' && at && at<count && abs((int)(2*at)-(int)count)<abs((int)(2*split)-(int)count))
            split=at;
    }
    return split;
}

static void settings_align_batch(float *v,DWORD count,int fl,float left,float right) {
    if (settings_measure_cap && count>=4 && fl>=7) settings_cap_y=settings_ink_center(v,fl);
    float top=v[1],bottom=v[1];
    for (DWORD i=1;i<count;i++) {
        top=min(top,v[i*fl+1]); bottom=max(bottom,v[i*fl+1]);
    }
    float cy=top+(bottom-top)*settings_cap_y;
    if (settings_caption && right-left>settings_limit) {
        DWORD split=settings_wrap_at(settings_caption,count);
        if (split) {
            float second=v[split*fl],half=7.5f*(*g_pScreenH/600.f);
            for (DWORD i=0;i<count;i++) {
                v[i*fl]+=settings_left-(i<split ? left : second);
                v[i*fl+1]+=settings_center_y-cy+(i<split ? -half : half);
            }
            return;
        }
    }
    float fit=!settings_caption && right-left>settings_limit ? settings_limit/(right-left) : 1.f;
    for (DWORD i=0;i<count;i++) {
        v[i*fl]=settings_left+(v[i*fl]-left)*fit;
        v[i*fl+1]=settings_center_y+(v[i*fl+1]-cy)*fit;
    }
}

static void settings_label(SettingsItem *item,float left,float center_y,float width) {
    float scale=*g_pScreenH/600.f;
    settings_left=(left+SETTINGS_INSET)*scale;
    settings_center_y=center_y*scale;
    settings_limit=(width-2*SETTINGS_INSET)*scale;
    /* 4EF060 inherits wrapping from the current widget. The wide stock
       font can split a caption into two draws, both aligned to the same
       origin. Keep one line for settings_align_batch to fit, then restore. */
    DWORD *wrap=(DWORD*)(*(BYTE**)(g_exe+TEXT_RVA)+0x20),saved=*wrap;
    *wrap=0;
    settings_text(item,left+SETTINGS_INSET,center_y-SETTINGS_PITCH*.5f,0);
    *wrap=saved;
    settings_left=0;
}

/* Use the game's own row font and queue. Header strings are borrowed by
   52A0E0, which copies them for the queue. They never enter the choices. */
static void settings_header(BYTE *popup,float left,float y,const char *name) {
    SettingsItem item={.owner=popup};
    settings_make(&item.text,name);
    settings_label(&item,left,y+(GRID_HEAD-4)*.5f,GRID_CELL);
    settings_drop(&item.text);
}

static void settings_choice(SettingsItem *item,float left,float top,int width,int hot,int current,DWORD *color) {
    if (hot || current) settings_rect(left+3,top+1,width-6,SETTINGS_PITCH-2,
                                     hot ? 0xff27476b : 0xff113b53);
    if (current) settings_rect(left+3,top+3,2,SETTINGS_PITCH-6,0xff68ddff);
    *color=hot ? 0xffffffff : current ? 0xff84e6ff : 0xffd5e3f3;
    settings_label(item,left,top+SETTINGS_PITCH*.5f,width);
}

static void __thiscall settings_draw(SettingsItem *item,float x,float y,int hover) {
    BYTE *popup=item->owner;
    int rows=settings_list_count(popup);
    if (!rows && !settings_table(popup)) {
        settings_text(item,x,y,hover);
        return;
    }
    SettingsItem **items=*(SettingsItem***)(popup+0xa4);
    if (item!=items[0]) return;
    static const char *titles[]={"4:3","16:9","16:10"};
    DWORD *color=(DWORD*)(*(BYTE**)(g_exe+TEXT_RVA)+0x14);
    DWORD saved=*color;
    /* Cover the menu text underneath, leaving the native corner trim. */
    int hot=*(int*)(popup+0x9c);
    if (rows) {
        int current=settings_current(),width=settings_list_width();
        settings_rect(x-4,y-4,width+8,rows*SETTINGS_PITCH+8,0xf509172b);
        for (int i=0;i<rows;i++) {
            settings_measure_cap=i==0;
            settings_choice(items[i],x,y+i*SETTINGS_PITCH,width,hot==i,current==i,color);
        }
        settings_measure_cap=0;
        *color=saved;
        return;
    }
    settings_rect(x-4,y-4,GRID_WIDTH+8,GRID_HEIGHT+8,0xf509172b);
    settings_rect(x+6,y+GRID_HEAD-4,GRID_WIDTH-12,1,0xff2a435d);
    for (int c=0;c<GRID_COLS;c++) {
        float left=x+c*GRID_CELL;
        *color=0xff82d9fa;
        settings_measure_cap=c==0;
        settings_header(popup,left,y,titles[c]);
        settings_measure_cap=0;
        for (int r=0;r<GRID_ROWS;r++) {
            int i=grid_index[c][r];
            if (i<0) break;
            WsMode m=popular_modes[i];
            float top=y+GRID_HEAD+r*SETTINGS_PITCH;
            int current=m.w==*g_pScreenW && m.h==*g_pScreenH;
            settings_choice(items[i],left,top,GRID_CELL,hot==i,current,color);
        }
    }
    *color=saved;
}

#include "graphics_menu.inc"

/* Check every E8 target and acquire all pages before installing the
   lookup for ThePopUp. Without that identity each wrapper just forwards. */
static void settings_install(BYTE *exe) {
    typedef struct { DWORD va,target; void *wrapper; } PopupCall;
    const PopupCall shared[]={
        {0x525f4b,0x525cd9,settings_height}, /* frame */
        {0x529892,0x525bf5,settings_width},  /* strip width */
        {0x5298ec,0x525cd9,settings_height}, /* strip height */
        {0x5268e4,0x52a0e0,settings_draw},
        {0x5295ba,0x525cd9,settings_input},  /* hover */
        {0x527f6b,0x525cd9,settings_input},  /* click */
        {0x73dd97,0x526ce8,settings_open},   /* Graphics */
        {0x73e848,0x526ce8,settings_open},   /* General */
        {0x536a39,0x504948,graphics_text_begin},
        {0x73b5f1,0x73b65d,graphics_select},
        {0x746076,0x733cf7,graphics_defaults},
        {0x73ace4,0x54f4ee,settings_lookup}
    };
    const PopupCall russian[]={
        {0x52371c,0x5234bb,settings_height},
        {0x527026,0x5233db,settings_width},
        {0x52707f,0x5234bb,settings_height},
        {0x5240ab,0x527872,settings_draw},
        {0x526d51,0x5234bb,settings_input},
        {0x525719,0x5234bb,settings_input},
        {0x732822,0x5244ae,settings_open},
        {0x7332d3,0x5244ae,settings_open},
        {0x533ffd,0x502c96,graphics_text_begin},
        {0x7300ad,0x730118,graphics_select},
        {0x73a936,0x7287f3,graphics_defaults},
        {0x72f7a3,0x54bd93,settings_lookup}
    };
    static const PopupCall disc[]={
        {0x5246db,0x524469,settings_height},
        {0x528022,0x524385,settings_width},
        {0x52807c,0x524469,settings_height},
        {0x525074,0x528870,settings_draw},
        {0x527d4a,0x524469,settings_input},
        {0x5266fb,0x524469,settings_input},
        {0x739c97,0x525478,settings_open},
        {0x73a748,0x525478,settings_open},
        {0x535779,0x5041f8,graphics_text_begin},
        {0x7374f1,0x73755d,graphics_select},
        {0x741f76,0x72fbf7,graphics_defaults},
        {0x736be4,0x54d87e,settings_lookup}
    };
    const PopupCall *calls=HGA(shared,russian,disc);
    _Static_assert(ARRAYSIZE(shared)==ARRAYSIZE(russian),"popup binding count");
    if ((DWORD)exe!=0x400000 || !g_popcall_resume || !settings_columns()) return;
    if (g_disc) {
        settings_make=(void*)0x588bf6;
        settings_drop=(void*)0x588b48;
        settings_text=(void*)0x528870;
        settings_general_ret=0x73a74d;
        settings_click_ret=0x526700;
        settings_hover_end=0x527ed0;
        settings_ignore=0x527879;
    }
    if (g_ru107) {
        settings_make=(void*)0x586cab;
        settings_drop=(void*)0x586bfd;
        settings_text=(void*)0x527872;
        settings_general_ret=0x7332d8;
        settings_click_ret=0x52571e;
        settings_hover_end=0x526ed4;
        settings_ignore=0x52688b;
    }
    for (unsigned i=0;i<ARRAYSIZE(shared);i++) {
        BYTE *p=(BYTE*)calls[i].va;
        if (!calls_target(p,calls[i].target)) {
            log_line("Settings: unexpected popup calls, using original list\n");
            return;
        }
    }
    DWORD old[ARRAYSIZE(shared)],tmp;
    unsigned n=0;
    while (n<ARRAYSIZE(shared) && VirtualProtect((void*)calls[n].va,5,PAGE_EXECUTE_READWRITE,&old[n])) n++;
    if (n==ARRAYSIZE(shared)) {
        for (unsigned i=0;i<n;i++) {
            BYTE *p=(BYTE*)calls[i].va;
            *(DWORD*)(p+1)=(DWORD)calls[i].wrapper-calls[i].va-5;
            FlushInstructionCache(GetCurrentProcess(),p,5);
        }
        log_line("Settings: three resolution columns and 20-unit dropdown rows installed\n");
        graphics_bind();
    }
    while (n) {
        --n;
        VirtualProtect((void*)calls[n].va,5,old[n],&tmp);
    }
}
