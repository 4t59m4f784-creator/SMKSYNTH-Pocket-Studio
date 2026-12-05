/* SPDX-License-Identifier: GPL-3.0-only */
static void project_panel(Panel *p)
{
    Ui *ui=p->ui;
    launcher_tabs(p,PROJECTS);
    if (p->consumed) return;
    uint8_t slots[PROJECT_SLOTS];
    const int count=project_slots(ui,slots);
    const int pages=count ? (count+PROJECTS_PER_PAGE-1)/PROJECTS_PER_PAGE : 1;
    const int first=ui->project_page*PROJECTS_PER_PAGE;
    const int w=(p->w-18)/2;
    for (int i=0;i<PROJECTS_PER_PAGE && first+i<count;i++) {
        const int slot=slots[first+i];
        if (button(p,7+i%2*(w+4),77+i/2*22,w,20,ui->projects[slot],slot==ui->project_pick))
            ui->project_pick=slot;
    }
    if (!count) fit(p,8,109,p->w-16,"No saved projects",MUTED,true);
    if (ui->project_page>0 && button(p,7,166,26,21,"<",false))
        select_project_rank(ui,slots,first-PROJECTS_PER_PAGE,count);
    if (ui->project_page+1<pages && button(p,36,166,26,21,">",false))
        select_project_rank(ui,slots,first+PROJECTS_PER_PAGE,count);
    if ((unsigned)ui->project_pick<PROJECT_SLOTS && ui->projects[ui->project_pick][0]) {
        if (button(p,67,166,61,21,"OPEN",false)) request_project(ui,PROJECT_OPEN,ui->project_pick);
        if (button(p,131,166,65,21,"RENAME",false)) request_project(ui,PROJECT_RENAME,ui->project_pick);
    }
    char label[32];
    snprintf(label,sizeof label,"%d SAVED  |  %d/%d",count,ui->project_page+1,pages);
    fit(p,200,171,p->w-208,label,MUTED,true);
    if (button(p,7,189,43,20,"NEW",false)) request_project(ui,PROJECT_NEW,0);
    if (button(p,54,189,87,20,"SAVE PROJECT",false)) request_project(ui,PROJECT_SAVE,0);
    if (button(p,145,189,69,20,"SAVE AS",false)) request_project(ui,PROJECT_SAVE_AS,0);
    if (ui->status_frames) fit(p,219,194,p->w-227,ui->status,MUTED,false);
}

static void section_focus(Ui *ui,int index)
{
    ui->section_pick=bound(index,0,ui->song->sections ? ui->song->sections-1 : 0);
    ui->arrange_first=ui->section_pick/12*12;
}

static void section_move(Ui *ui,int direction)
{
    int from=ui->section_pick, to=from+direction;
    if ((unsigned)to>=ui->song->sections) return;
    Section *rows=ui->song->section, swap=rows[from];
    rows[from]=rows[to];
    rows[to]=swap;
    section_focus(ui,to);
    arrangement_changed(ui);
}

static void section_add(Ui *ui,bool copy)
{
    Song *song=ui->song;
    if (song->sections==SONG_ROWS) return;
    int at=song->sections ? ui->section_pick+1 : 0;
    if (!(ui->populated_patterns&(1u<<ui->pattern_focus)) && !copy) {
        ui_message(ui,"Choose a pattern with events in STEP or DRUM");
        return;
    }
    Section row={.pattern=ui->pattern_focus,.repeats=1};
    if (copy && song->sections) row=song->section[ui->section_pick];
    memmove(song->section+at+1,song->section+at,(song->sections-at)*sizeof row);
    song->section[at]=row;
    song->sections++;
    section_focus(ui,at);
    arrangement_changed(ui);
}

static void section_delete(Ui *ui)
{
    Song *song=ui->song;
    int at=ui->section_pick;
    if (at>=song->sections) return;
    song->sections--;
    memmove(song->section+at,song->section+at+1,(song->sections-at)*sizeof(Section));
    memset(song->section+song->sections,0,sizeof(Section));
    section_focus(ui,at);
    arrangement_changed(ui);
}

static void section_value(Ui *ui,int field,int value)
{
    if (!ui->song->sections) return;
    Section *r=&ui->song->section[ui->section_pick];
    switch(field) {
    case 0: r->pattern=bound(r->pattern+value,0,PATTERNS-1); break;
    case 1: r->repeats=bound(r->repeats+value,1,32); break;
    case 2: r->transpose=bound(r->transpose+value,-24,24); break;
    case 3:
        if (!r->bpm) r->bpm=ui->song->bpm;
        else r->bpm=r->bpm+value<40 ? 0 : bound(r->bpm+value,40,240);
        break;
    }
    arrangement_changed(ui);
}

static void arrangement_overview(Panel *p)
{
    Ui *ui=p->ui;
    const Song *song=ui->song;
    const int active=ui->meter.section;
    char line[48];
    if (active>=0) snprintf(line,sizeof line,"SONG PLAYING   |   SECTION %02d / %02u",active+1,song->sections);
    else snprintf(line,sizeof line,"%s   |   %u SECTIONS",ui->meter.playing?"PATTERN PLAYING":"STOPPED",song->sections);
    fit(p,8,58,p->w-16,line,INK,false);

    if (!song->sections) {
        frame(p,7,76,p->w-14,69,WELL,LINE);
        fit(p,14,89,p->w-28,"Your arrangement is empty",INK,true);
        fit(p,14,111,p->w-28,"Choose a pattern to add the first section.",MUTED,true);
    }
    const int w=(p->w-14)/6;
    for (int i=0;i<12 && ui->arrange_first+i<song->sections;i++) {
        const int index=ui->arrange_first+i;
        const Section *r=&song->section[index];
        const int x=7+i%6*w,y=76+i/6*35;
        const uint32_t edge=active==index ? INK : ui->section_pick==index ? BLUE : LINE;
        frame(p,x,y,w-2,33,pattern_fill(ui,r->pattern),edge);
        snprintf(line,sizeof line,"%02d  ×%u",index+1,r->repeats);
        fit(p,x+3,y+2,w-8,line,INK,false);
        const char *name=*r->name?r->name:song->pattern_name[r->pattern];
        if (*name) snprintf(line,sizeof line,"P%02u %s",r->pattern+1,name);
        else snprintf(line,sizeof line,"P%02u",r->pattern+1);
        fit(p,x+3,y+14,w-8,line,INK,false);
        if (index==ui->section_pick) rect(p,x+2,y+2,w-6,1,BLUE);
        if (active==index) {
            const unsigned length=song->pattern[ui->meter.active].length;
            const unsigned steps=bound(ui->meter.repeat,0,r->repeats-1)*length+bound(ui->meter.step+1,0,length);
            rect(p,x+2,y+29,(w-6)*steps/(length*r->repeats),2,INK);
        }
        if (hit(p,x,y,w-2,33,false)) section_focus(ui,index);
    }
    scope(p,7,150,p->w-14,43);
    unsigned steps;
    const unsigned total=song_duration_ms(song,&steps)/1000u;
    const unsigned elapsed=ui->meter.song_elapsed_ms/1000u;
    snprintf(line,sizeof line,"%02u:%02u / %02u:%02u",elapsed/60,elapsed%60,total/60,total%60);
    fit(p,8,196,p->w/3,line,MUTED,false);
    if ((unsigned)active<song->sections) {
        snprintf(line,sizeof line,"REP %d / %u",ui->meter.repeat+1,song->section[active].repeats);
        fit(p,p->w/3,196,p->w/3,line,INK,true);
    }
    if (active>=0 && ui->meter.queued>=0) {
        snprintf(line,sizeof line,"NEXT P%02d",ui->meter.queued+1);
        fit(p,p->w*2/3,196,p->w/3-8,line,MUTED,true);
    }
}

static void arrangement(Panel *p)
{
    Ui *ui=p->ui;
    Song *song=ui->song;
    if (p->view==&ui->view[0] && ui->view[1].page==ARRANGE) { arrangement_overview(p); return; }
    launcher_tabs(p,ARRANGE);
    if (p->consumed) return;
    if (!song->sections) {
        pattern_bank(p,78,true);
        if (button(p,7,177,p->w-14,21,"+ ADD FIRST SECTION",false)) section_add(ui,false);
        fit(p,8,199,p->w-16,ui->status_frames ? ui->status :
            ui->populated_patterns ? "Select a pattern, then add the first section." : "Program events in STEP or DRUM first.",MUTED,false);
        return;
    }
    Section *r=&song->section[ui->section_pick];
    char label[60];
    snprintf(label,sizeof label,"SECTION %02d   P%02u  %s   ×%u",ui->section_pick+1,r->pattern+1,
             *r->name?r->name:song->pattern_name[r->pattern],r->repeats);
    frame(p,7,77,p->w-14,21,pattern_fill(ui,r->pattern),BLUE);
    fit(p,13,81,p->w-26,label,INK,false);
    const int values[]={r->pattern+1,r->repeats,r->transpose,r->bpm};
    static const char *const labels[]={"PAT","REP","TRANS","BPM"};
    const int field=(p->w-14)/4;
    for (int i=0;i<4;i++) {
        const int x=7+i*field;
        if (i==3 && !values[i]) snprintf(label,sizeof label,"AUTO");
        else snprintf(label,sizeof label,"%d",values[i]);
        fit(p,x,100,field-3,labels[i],MUTED,true);
        if (button(p,x,113,15,21,"-",false)) section_value(ui,i,-1);
        if (button(p,x+16,113,field-35,21,label,p->view->row==i)) {
            p->view->row=i;
            if (i==3 && r->bpm) { r->bpm=0; arrangement_changed(ui); }
        }
        if (button(p,x+field-18,113,15,21,"+",false)) section_value(ui,i,1);
    }
    for (int t=0;t<PARTS;t++) {
        const bool on=!(r->mute&(1u<<t));
        const int x=7+t*field;
        snprintf(label,sizeof label,"%c %s",'A'+t,on?"ON":"OFF");
        frame(p,x,138,field-3,21,CARD,on?colors[t]:LINE);
        fit(p,x+2,143,field-7,label,on?colors[t]:MUTED,true);
        if (hit(p,x,138,field-3,21,false)) { r->mute^=1u<<t; arrangement_changed(ui); }
    }
    static const char *const actions[]={"ADD","DUP","NAME","UP","DOWN","DEL"};
    const int w=(p->w-14)/6;
    for (int i=0;i<6;i++) if (button(p,7+i*w,162,w-3,20,actions[i],false)) {
        if (i<2) section_add(ui,i==1);
        else if (i==2) text_begin(ui,TEXT_SECTION,r->name,MODAL_NONE);
        else if (i<5) section_move(ui,i==3?-1:1);
        else { ui->pending_action=0; ui->modal=MODAL_DELETE; }
    }
    const int nav=(p->w-14)/4;
    if (button(p,7,186,nav-3,21,"PREV",false)) section_focus(ui,ui->section_pick-1);
    if (button(p,7+nav,186,nav-3,21,"NEXT",false)) section_focus(ui,ui->section_pick+1);
    snprintf(label,sizeof label,"%02d / %02u",ui->section_pick+1,song->sections);
    fit(p,7+2*nav,191,nav-3,label,MUTED,true);
    if (button(p,7+3*nav,186,nav-3,21,"LOOP",song->loop)) { song->loop^=1; arrangement_changed(ui); }
}

static void xy_pad(Panel *p)
{
    Ui *ui=p->ui;
    if (button(p,7,54,51,24,"KEYS",false)) { reset_xy(ui); open_page(p,KEYS); }
    if (button(p,62,54,61,24,"CHORD",false)) { reset_xy(ui); open_page(p,CUSTOM_CHORDS); }
    if (button(p,127,54,68,24,"HOLD XY",ui->xy_hold)) {
        ui->xy_hold=!ui->xy_hold;
        if (!ui->xy_hold) reset_xy(ui);
    }
    if (button(p,199,54,54,24,"RESET",false)) reset_xy(ui);
    hold_button(p,257,54,p->w-264,24);
    if (part(ui)->engine!=ANALOG) { text(p,8,96,"Select an ANALOG track with ZL or ZR.",MUTED); return; }
    const int x=7,y=96,w=p->w-14,h=107;
    int max_x=dsp_param(ANALOG,1,0,0,0).max;
    int max_y=dsp_param(ANALOG,1,0,1,0).max;
    frame(p,x,y,w,h,WELL,p->color);
    for (int i=1;i<8;i++) rect(p,x+w*i/8,y+1,1,h-2,LINE);
    for (int i=1;i<4;i++) rect(p,x+1,y+h*i/4,w-2,1,LINE);
    text(p,8,81,"Y RESONANCE",p->color);
    fit(p,p->w-124,81,116,"X CUTOFF",p->color,true);
    if (p->pass==PRESS && hit(p,x,y,w,h,false)) ui->xy_origin=true;
    if (p->pass!=DRAW && ui->xy_origin) {
        ui->xy_cutoff=bound(p->x-x,0,w-1)*max_x/(w-1);
        ui->xy_resonance=(h-1-bound(p->y-y,0,h-1))*max_y/(h-1);
        ui->xy_engaged=true;
        ui->touch_output=true;
        ui_platform_xy(ui->selected,ui->xy_cutoff,ui->xy_resonance);
    }
    if (ui->xy_engaged) {
        int a=x+2+(w-5)*ui->xy_cutoff/max_x;
        int b=y+h-3-(h-5)*ui->xy_resonance/max_y;
        rect(p,a,y+1,1,h-2,p->color);
        rect(p,x+1,b,w-2,1,p->color);
        rect(p,a-2,b-2,5,5,INK);
    }
}

static void chord_grid(Panel *p,bool build,int y,int h)
{
    Ui *ui=p->ui;
    int w=(p->w-14)/4;
    for (int i=0;i<CHORD_PADS;i++) {
        const ChordPad *pad=&ui->song->chord[i];
        char label[NAME_BYTES+8];
        snprintf(label,sizeof label,"%02d%s%s",i+1,pad->name[0] && pad->count ? " " : "",
                 pad->count ? pad->name : "");
        int x=7+i%4*w, row=y+i/4*h;
        bool focused=build ? i==ui->chord_pick : i==p->view->cursor;
        if (button(p,x,row,w-2,h-2,label,focused)) {
            if (build) chord_select(ui,i);
            else { p->view->cursor=i; play_chord(ui,i); }
        }
        if (pad->count) rect(p,x+2,row+3,2,h-8,p->color);
    }
}

static void custom_chords(Panel *p,bool build)
{
    Ui *ui=p->ui;
    if (button(p,7,54,81,22,"SUGGESTED",false)) {
        if (build) chord_change_page(ui,CHORD); else p->view->page=CHORD;
    }
    if (button(p,91,54,105,22,build?"PERFORMANCE":"BUILD CHORDS",false)) {
        if (build) chord_change_page(ui,CUSTOM_CHORDS);
        else { chord_begin(ui); p->view->page=BUILD_CHORDS; }
    }
    if (button(p,199,54,53,22,"XY PAD",false)) {
        if (build) chord_change_page(ui,XY); else p->view->page=XY;
    }
    hold_button(p,255,54,p->w-262,22);
    if (!build) {
        chord_grid(p,false,83,28);
        if (part(ui)->engine!=ANALOG) text(p,8,196,"Select an ANALOG track to play chords.",MUTED);
        return;
    }
    chord_grid(p,true,77,16);
    if (button(p,7,141,35,18,"OCT-",false)) ui->key_base=bound(ui->key_base-12,0,108);
    if (button(p,45,141,35,18,"OCT+",false)) ui->key_base=bound(ui->key_base+12,0,108);
    label_num(p,85,145,"C",ui->key_base/12-1,MUTED);
    if (button(p,112,141,58,18,"PREVIEW",false)) {
        ChordPad *edit=&ui->chord_edit;
        preview_notes(ui,edit->note,edit->velocity,edit->count,35);
    }
    if (button(p,173,141,64,18,"SAVE CHORD",ui->chord_dirty)) chord_commit(ui);
    if (button(p,240,141,73,18,p->view->row?"EDIT NOTES":"OPERATIONS",false)) p->view->row^=1;
    if (!p->view->row) keyboard(p,161,46,2,false);
    else {
        int w=(p->w-16)/3;
        const char *labels[]={"CLEAR","REVERT","COPY","PASTE","RENAME","DELETE"};
        for (int i=0;i<6;i++) if (button(p,7+i%3*w,162+i/3*22,w-2,20,labels[i],false)) {
            switch(i) {
            case 0: ui->chord_edit.count=0; ui->chord_dirty=true; break;
            case 1: chord_begin(ui); break;
            case 2: ui->chord_copy=ui->chord_edit; ui->chord_copied=true; ui_message(ui,"Chord copied"); break;
            case 3: if (ui->chord_copied) { ui->chord_edit=ui->chord_copy; ui->chord_dirty=true; } break;
            case 4: text_begin(ui,TEXT_CHORD,ui->chord_edit.name,MODAL_NONE); break;
            case 5: ui->pending_action=1; ui->modal=MODAL_DELETE; break;
            }
        }
    }
}

static void chord_summary(Panel *p)
{
    Ui *ui=p->ui;
    ChordPad *pad=&ui->chord_edit;
    char name[11], label[NAME_BYTES+32], notes[76]="";
    snprintf(label,sizeof label,"Track %c   %s",'A'+ui->selected,track_name(part(ui),name));
    fit(p,8,59,p->w-16,label,INK,false);
    snprintf(label,sizeof label,"Pad %02d   %s%s",ui->chord_pick+1,pad->name,ui->chord_dirty?"  *":"");
    fit(p,8,82,p->w-16,label,p->color,false);
    for (int i=0;i<pad->count;i++) {
        char note[8];
        note_name(note,pad->note[i]);
        snprintf(notes+strlen(notes),sizeof notes-strlen(notes),"%s  ",note);
    }
    fit(p,8,106,p->w-16,pad->count ? notes : "Empty pad",INK,false);
    label_num(p,8,126,"NOTES  ",pad->count,MUTED);
    for (int i=0;i<16;i++) {
        char text[5];
        snprintf(text,sizeof text,"%02d",i+1);
        button(p,8+i%8*48,150+i/8*24,45,21,text,ui->song->chord[i].count!=0);
    }
    if (ui->status_frames) fit(p,8,199,p->w-16,ui->status,MUTED,false);
}
