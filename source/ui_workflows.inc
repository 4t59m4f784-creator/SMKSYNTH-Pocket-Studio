/* SPDX-License-Identifier: GPL-3.0-only */
enum { PROJECT_NEW, PROJECT_OPEN, PROJECT_SAVE, PROJECT_SAVE_AS, PROJECT_RENAME };
enum { PATCH_KIT=256 };

enum { PROJECTS_PER_PAGE=8 };

static int project_slots(const Ui *ui,uint8_t slots[PROJECT_SLOTS])
{
    int count=0;
    for (int i=0;i<PROJECT_SLOTS;i++)
        if (ui->projects[i][0]) slots[count++]=i;
    return count;
}

static int project_rank(const Ui *ui,const uint8_t *slots,int count)
{
    for (int i=0;i<count;i++) if (slots[i]==ui->project_pick) return i;
    return 0;
}

static void select_project_rank(Ui *ui,const uint8_t *slots,int rank,int count)
{
    rank=bound(rank,0,count ? count-1 : 0);
    ui->project_pick=count ? slots[rank] : -1;
    ui->project_page=rank/PROJECTS_PER_PAGE;
}

static void move_project(Ui *ui,int delta)
{
    uint8_t slots[PROJECT_SLOTS];
    int count=project_slots(ui,slots);
    select_project_rank(ui,slots,project_rank(ui,slots,count)+delta,count);
}

static void project_list(Ui *ui)
{
    memset(ui->projects,0,sizeof ui->projects);
    ui_platform_project_list(ui->projects);
    move_project(ui,0);
}

static bool named(const char *name)
{
    return name[strspn(name," ")]!=0;
}

static int free_project(Ui *ui)
{
    for (int i=4;i<PROJECT_SLOTS;i++) if (!ui->projects[i][0]) return i;
    return -1;
}

static bool store_project(Ui *ui,int id,const char *name)
{
    finish_recording(ui);
    if (id<0) { ui_message(ui,"Project library is full"); return false; }
    char previous[NAME_BYTES];
    memcpy(previous,ui->song->title,sizeof previous);
    if (name!=ui->song->title) snprintf(ui->song->title,NAME_BYTES,"%s",name);
    if (!ui_platform_store(id,true)) {
        memcpy(ui->song->title,previous,sizeof previous);
        ui_message(ui,"Save failed / project still unsaved");
        return false;
    }
    snprintf(ui->projects[id],NAME_BYTES,"%s",ui->song->title);
    ui->project_id=ui->project_pick=id;
    move_project(ui,0);
    ui->dirty=false;
    ui_message(ui,"Project saved");
    return true;
}

static void new_project(Ui *ui,const char *name)
{
    ui->record_project++;
    stop_all(ui);
    song_new(ui->song,name);
    ui_reset_project_view(ui);
    ui->dirty=true;
    ui->project_id=-1;
    ui->section_pick=ui->chord_pick=0;
    ui->chord_dirty=false;
    ui->chord_edit=(ChordPad){0};
    ui_platform_song();
    ui_message(ui,"New project");
}

static void open_project(Ui *ui,int id)
{
    if (!ui_platform_store(id,false)) { ui_message(ui,"Could not open project"); return; }
    ui->record_project++;
    ui->recording_notes=false;
    stop_all(ui);
    ui->project_id=id;
    ui->project_pick=id;
    ui->dirty=ui->chord_dirty=false;
    ui->section_pick=ui->chord_pick=0;
    ui->chord_edit=ui->song->chord[0];
    ui_reset_project_view(ui);
    ui_platform_song();
    ui_message(ui,"Project loaded");
}

static void text_begin(Ui *ui,TextAction action,const char *initial,Modal back)
{
    snprintf(ui->entry,sizeof ui->entry,"%s",initial);
    ui->caret=strlen(ui->entry);
    ui->text_set=0;
    ui->text_back=back;
    ui->text_action=action;
    ui->status_frames=0;
    ui->modal=MODAL_TEXT;
}

static void start_project(Ui *ui,int action,int id)
{
    char name[NAME_BYTES];
    snprintf(name,sizeof name,"%s",ui->song->title);
    ui->modal=MODAL_NONE;
    switch (action) {
    case PROJECT_OPEN: open_project(ui,id); break;
    case PROJECT_NEW: text_begin(ui,TEXT_NEW,"",MODAL_NONE); break;
    case PROJECT_SAVE:
        if (ui->project_id>=0) store_project(ui,ui->project_id,song_title(ui->song));
        else text_begin(ui,TEXT_SAVE,name,MODAL_NONE);
        break;
    case PROJECT_SAVE_AS:
        text_begin(ui,TEXT_SAVE_AS,name,MODAL_NONE);
        break;
    case PROJECT_RENAME:
        ui->pending_id=id;
        text_begin(ui,TEXT_RENAME_PROJECT,ui->projects[id],MODAL_NONE);
        break;
    }
}

static void request_project(Ui *ui,int action,int id)
{
    finish_recording(ui);
    if ((action==PROJECT_NEW || action==PROJECT_OPEN) && (ui->dirty || ui->chord_dirty)) {
        ui->pending_action=action;
        ui->pending_id=id;
        ui->modal=MODAL_DIRTY;
    } else {
        ui->pending_action=-1;
        start_project(ui,action,id);
    }
}

static void refresh_presets(Ui *ui,Engine engine)
{
    for (int i=0;i<PERSONAL;i++) {
        Preset *preset=&ui->presets[engine][i];
        memset(preset,0,sizeof *preset);
        if (!ui_platform_preset(engine,i,preset,false)) memset(preset,0,sizeof *preset);
    }
}

static void open_presets(Ui *ui,View *v)
{
    Part *track=part(ui);
    refresh_presets(ui,track->engine);
    ui->preset_personal=track->personal[0]!=0;
    v->back=SOUND;
    v->page=BROWSER;
    v->preset_base=ui->preset_personal ? 0 : track->preset/8*8;
}

static int find_preset(const Ui *ui,Engine engine,const char *name)
{
    if (!*name) return -1;
    for (int i=0;i<PERSONAL;i++)
        if (!strcmp(ui->presets[engine][i].name,name)) return i;
    return -1;
}

static bool preset_modified(Ui *ui,const Part *track)
{
    if (track->personal[0]) {
        int i=find_preset(ui,track->engine,track->personal);
        return i<0 || memcmp(track->patch,ui->presets[track->engine][i].patch,PATCH)!=0;
    }
    static Part original;
    dsp_patch(&original,track->engine,track->preset);
    return memcmp(original.patch,track->patch,PATCH)!=0;
}

static void load_preset(Ui *ui,int target)
{
    release_now(ui);
    clear_preview(ui);
    reset_xy(ui);
    Part *track=part(ui);
    if (target>=128 && target<128+PERSONAL) {
        const Preset *preset=&ui->presets[track->engine][target-128];
        memcpy(track->patch,preset->patch,PATCH);
        memcpy(track->personal,preset->name,NAME_BYTES);
        if (track->engine==DRUM_X) track->preset=preset->kit;
    } else if (target==PATCH_KIT) {
        dsp_patch(track,track->engine==ANALOG ? DRUM_X : ANALOG,0);
        if (track->engine==DRUM_X) ui->drum=ui->selected;
        bottom(ui)->bank=0;
    } else dsp_patch(track,track->engine,target);
    sound_changed(ui,EDIT_PATCH);
}

static void request_preset(Ui *ui,int target)
{
    if (preset_modified(ui,part(ui))) {
        ui->preset_target=target;
        ui->modal=MODAL_PATCH;
    } else load_preset(ui,target);
}

static bool write_preset(Ui *ui,int index,bool rename)
{
    Part *track=part(ui);
    Engine engine=track->engine;
    if (!named(ui->name_input)) { ui_message(ui,"Enter a preset name"); return false; }
    int duplicate=find_preset(ui,engine,ui->name_input);
    if (duplicate>=0 && duplicate!=index) { ui_message(ui,"Name already used"); return false; }
    if (index<0) {
        for (int i=0;i<PERSONAL;i++) if (!ui->presets[engine][i].name[0]) { index=i; break; }
        if (index<0) { ui_message(ui,"Personal library is full"); return false; }
    }
    Preset *stored=&ui->presets[engine][index], preset=*stored;
    bool current_name=stored->name[0] && !strcmp(track->personal,stored->name);
    snprintf(preset.name,sizeof preset.name,"%s",ui->name_input);
    if (!rename) {
        memcpy(preset.patch,track->patch,PATCH);
        preset.kit=track->preset;
    }
    if (!ui_platform_preset(engine,index,&preset,true)) {
        ui_message(ui,"Could not save preset");
        return false;
    }
    *stored=preset;
    if (!rename || current_name) {
        memcpy(track->personal,preset.name,NAME_BYTES);
        ui->dirty=true;
    }
    ui_message(ui,rename ? "Preset renamed" : "Preset saved");
    ui->modal=MODAL_NONE;
    return true;
}

static void chord_begin(Ui *ui)
{
    ui->chord_edit=ui->song->chord[ui->chord_pick];
    ui->chord_dirty=false;
}

static void chord_commit(Ui *ui)
{
    ui->song->chord[ui->chord_pick]=ui->chord_edit;
    ui->chord_dirty=false;
    ui->dirty=true;
    ui_message(ui,ui->chord_edit.count ? "Chord saved in project" : "Empty pad saved");
}

static void chord_select(Ui *ui,int target)
{
    if (target==ui->chord_pick) return;
    if (ui->chord_dirty) {
        ui->pending_id=target;
        ui->modal=MODAL_CHORD;
        return;
    }
    ui->chord_pick=target;
    chord_begin(ui);
}

static void chord_exit(Ui *ui,Page page,int target)
{
    ui->modal=MODAL_NONE;
    if (target>=0) chord_select(ui,target);
    else if (launcher_page(page)) open_page(&(Panel){.ui=ui,.view=bottom(ui)},page);
    else bottom(ui)->page=page;
}

static void chord_change_page(Ui *ui,Page page)
{
    if (ui->chord_dirty) {
        ui->pending_id=-1;
        ui->pending_action=page;
        ui->modal=MODAL_CHORD;
    } else bottom(ui)->page=page;
}

static void chord_note(Ui *ui,int pitch)
{
    if ((unsigned)pitch>=NOTES) return;
    ChordPad *pad=&ui->chord_edit;
    int i=0;
    while (i<pad->count && pad->note[i]<pitch) i++;
    if (i<pad->count && pad->note[i]==pitch) {
        pad->count--;
        memmove(pad->note+i,pad->note+i+1,pad->count-i);
        memmove(pad->velocity+i,pad->velocity+i+1,pad->count-i);
        pad->note[pad->count]=pad->velocity[pad->count]=0;
    } else {
        if (pad->count==CHORD_NOTES) { ui_message(ui,"Eight notes per pad"); return; }
        memmove(pad->note+i+1,pad->note+i,pad->count-i);
        memmove(pad->velocity+i+1,pad->velocity+i,pad->count-i);
        pad->count++;
        pad->note[i]=pitch;
        pad->velocity[i]=ui->velocity;
        preview_notes(ui,pad->note+i,pad->velocity+i,1,12);
    }
    ui->chord_dirty=true;
}

static void play_chord(Ui *ui,int index)
{
    const ChordPad *pad=&ui->song->chord[index];
    const Pattern *pat=ui->meter.playing && ui->song->song_mode ?
        &ui->song->pattern[ui->meter.active] : current(ui);
    if (!pad->count || pat->part[ui->selected].engine!=ANALOG) return;
    int notes[CHORD_NOTES];
    for (int i=0;i<pad->count;i++) notes[i]=pad->note[i];
    notes_from(ui,ui->selected,notes,pad->velocity,pad->count,true,NOTE_CHORD);
}

static int caret_shift(const char *text,int pos,int direction)
{
    if (direction<0 && pos>0) do { pos--; } while (pos>0 && ((uint8_t)text[pos]&0xc0)==0x80);
    if (direction>0 && text[pos]) do { pos++; } while (((uint8_t)text[pos]&0xc0)==0x80);
    return pos;
}

static void text_insert(Ui *ui,const char *value)
{
    int n=strlen(value), len=strlen(ui->entry);
    if (n+len>=NAME_BYTES) return;
    memmove(ui->entry+ui->caret+n,ui->entry+ui->caret,len-ui->caret+1);
    memcpy(ui->entry+ui->caret,value,n);
    ui->caret+=n;
}

static void text_erase(Ui *ui)
{
    int at=caret_shift(ui->entry,ui->caret,-1);
    memmove(ui->entry+at,ui->entry+ui->caret,strlen(ui->entry+ui->caret)+1);
    ui->caret=at;
}

static void text_finish(Ui *ui)
{
    TextAction action=ui->text_action;
    if (!named(ui->entry) && action!=TEXT_PATTERN && action!=TEXT_SECTION && action!=TEXT_CHORD) {
        ui_message(ui,"Enter a name");
        return;
    }
    ui->modal=ui->text_back;
    switch(action) {
    case TEXT_NEW: new_project(ui,ui->entry); break;
    case TEXT_SAVE: case TEXT_SAVE_AS:
        if (action==TEXT_SAVE_AS && !strcmp(ui->entry,ui->song->title)) {
            ui_message(ui,"Choose a new name for the copy");
            ui->modal=MODAL_TEXT;
            break;
        }
        if (store_project(ui,free_project(ui),ui->entry)) {
            if (action==TEXT_SAVE && ui->pending_action>=0) {
                int next=ui->pending_action, id=ui->pending_id;
                ui->pending_action=-1;
                start_project(ui,next,id);
            }
        } else ui->modal=MODAL_TEXT;
        break;
    case TEXT_RENAME_PROJECT:
        if (ui->pending_id==ui->project_id) {
            snprintf(ui->song->title,NAME_BYTES,"%s",ui->entry);
            ui->dirty=true;
            ui_message(ui,"Name changed / use SAVE");
        } else if (ui_platform_rename_project(ui->pending_id,ui->entry)) {
            project_list(ui);
            ui_message(ui,"Project renamed");
        } else ui_message(ui,"Could not rename project");
        break;
    case TEXT_PATTERN:
        snprintf(ui->song->pattern_name[ui->song->selected],NAME_BYTES,"%s",ui->entry);
        ui->dirty=true;
        break;
    case TEXT_SECTION:
        snprintf(ui->song->section[ui->section_pick].name,NAME_BYTES,"%s",ui->entry);
        ui->dirty=true;
        break;
    case TEXT_CHORD:
        snprintf(ui->chord_edit.name,NAME_BYTES,"%s",ui->entry);
        ui->chord_dirty=true;
        break;
    case TEXT_PRESET: case TEXT_RENAME_PRESET:
        snprintf(ui->name_input,NAME_BYTES,"%s",ui->entry);
        if (action==TEXT_RENAME_PRESET && !write_preset(ui,ui->preset_target,true)) ui->modal=MODAL_TEXT;
        break;
    }
}

static void text_cancel(Ui *ui)
{
    ui->modal=ui->text_back;
    ui->pending_action=-1;
}

static void text_keyboard(Panel *p)
{
    Ui *ui=p->ui;
    frame(p,7,30,p->w-14,33,WELL,p->color);
    static const char *const titles[]={
        "NEW PROJECT","SAVE PROJECT","SAVE AS PROJECT","RENAME PROJECT",
        "RENAME PATTERN","RENAME SECTION","RENAME CHORD","SAVE PRESET","RENAME PRESET"
    };
    fit(p,8,12,p->w-16,titles[ui->text_action],p->color,false);
    char marked[NAME_BYTES+1];
    memcpy(marked,ui->entry,ui->caret);
    marked[ui->caret]='|';
    strcpy(marked+ui->caret+1,ui->entry+ui->caret);
    fit(p,14,40,p->w-28,marked,INK,false);
    static const char *const keys[4][3]={
        {"qwertyuiop","asdfghjkl","zxcvbnm"},
        {"QWERTYUIOP","ASDFGHJKL","ZXCVBNM"},
        {"1234567890","-_.!@#&()+","[];,'=?"},
        {"áàâãäéêëíï","óôõöúüçñ","ÁÀÂÃÉÊÍÓÔÕÚÇ"}
    };
    for (int row=0;row<3;row++) {
        const char *key=keys[ui->text_set][row];
        int i=0;
        while (*key) {
            int size=((uint8_t)*key>=0xc0) ? 2 : 1;
            const int w=(p->w-14)/(ui->text_set==3 ? 12 : 10);
            char label[3]={key[0], size==2 ? key[1] : 0, 0};
            if (button(p,7+i*w,69+row*32,w-2,29,label,false)) text_insert(ui,label);
            key+=size;
            i++;
        }
    }
    if (button(p,7,165,50,27,"SHIFT",ui->text_set==1)) ui->text_set=ui->text_set==1 ? 0 : 1;
    if (button(p,60,165,40,27,"123",ui->text_set==2)) ui->text_set=ui->text_set==2 ? 0 : 2;
    if (button(p,103,165,38,27,"ÁÇ",ui->text_set==3)) ui->text_set=ui->text_set==3 ? 0 : 3;
    if (button(p,144,165,p->w-217,27,"SPACE",false)) text_insert(ui," ");
    if (button(p,p->w-70,165,63,27,"BACKSPACE",false)) text_erase(ui);
    if (button(p,7,199,34,30,"<",false)) ui->caret=caret_shift(ui->entry,ui->caret,-1);
    if (button(p,45,199,34,30,">",false)) ui->caret=caret_shift(ui->entry,ui->caret,1);
    if (button(p,86,199,83,30,"CANCEL",false)) text_cancel(ui);
    if (button(p,p->w-93,199,86,30,"OK",true)) text_finish(ui);
    if (ui->status_frames) fit(p,173,206,p->w-271,ui->status,MUTED,false);
}

static void modal_cancel(Ui *ui)
{
    if (ui->modal==MODAL_TEXT) {
        if (ui->text_action==TEXT_SAVE) ui->pending_action=-1;
        ui->modal=ui->text_back;
    } else if (ui->modal==MODAL_OVERWRITE) ui->modal=MODAL_PRESET;
    else ui->modal=MODAL_NONE;
}

static bool length_repeat_available(Ui *ui)
{
    const Pattern *pattern=current(ui);
    return ui->length_target>pattern->length && pattern_has_events(pattern,0,pattern->length);
}

static void length_select(Ui *ui,int target)
{
    ui->length_target=bound(target,16,STEPS);
    ui->length_focus=0;
}

static void length_key(Ui *ui,Input input)
{
    if (input==INPUT_LEFT || input==INPUT_RIGHT)
        length_select(ui,ui->length_target+(input==INPUT_LEFT ? -16 : 16));
    else if (input==INPUT_UP || input==INPUT_DOWN) {
        const int direction=input==INPUT_UP ? -1 : 1;
        int focus=bound(ui->length_focus+direction,0,2);
        if (focus==1 && !length_repeat_available(ui)) focus+=direction;
        ui->length_focus=focus;
    } else if (input==INPUT_OK) {
        if (ui->length_focus==2 || ui->length_target==current(ui)->length)
            modal_cancel(ui);
        else apply_length(ui,ui->length_focus==1 && length_repeat_available(ui));
    }
}

static void length_panel(Panel *p)
{
    Ui *ui=p->ui;
    const Pattern *pattern=current(ui);
    const int old=pattern->length;
    frame(p,7,8,p->w-14,220,CARD,p->color);
    fit(p,17,20,p->w-34,"PATTERN LENGTH",p->color,false);
    char label[36];
    snprintf(label,sizeof label,"%d > %d STEPS",old,ui->length_target);
    fit(p,17,45,p->w-34,label,INK,false);
    const int width=(p->w-32)/4;
    for (int i=0;i<STEPS/16;i++) {
        const int value=16*(i+1);
        char steps[6];
        snprintf(steps,sizeof steps,"%d",value);
        if (button(p,16+(i%4)*width,62+(i/4)*25,width-3,23,steps,ui->length_target==value))
            length_select(ui,value);
    }
    const int target=ui->length_target;
    const bool repeat=length_repeat_available(ui);
    if (target<old && pattern_has_events(pattern,target,STEPS))
        fit(p,17,113,p->w-34,"Events after the new end will be deleted.",INK,false);
    if (target>old)
        fit(p,17,113,p->w-34,repeat ? "Extend empty or repeat the original steps." : "New steps will be empty.",MUTED,false);
    if (target!=old && button(p,16,127,p->w-32,28,
        target>old ? "EXTEND" : "CONFIRM SHORTEN",ui->length_focus==0)) apply_length(ui,false);
    if (repeat && button(p,16,160,p->w-32,28,"REPEAT",ui->length_focus==1)) apply_length(ui,true);
    if (button(p,16,193,p->w-32,28,"CANCEL",ui->length_focus==2)) modal_cancel(ui);
}

static void modal_panel(Panel *p)
{
    Ui *ui=p->ui;
    if (ui->modal==MODAL_TEXT) { text_keyboard(p); return; }
    if (ui->modal==MODAL_LENGTH) { length_panel(p); return; }
    if (ui->modal==MODAL_COLOR) { color_panel(p); return; }
    const char *title="", *body="";
    switch(ui->modal) {
    case MODAL_DIRTY: title="UNSAVED PROJECT"; body="Save your work before continuing?"; break;
    case MODAL_CHORD: title="UNSAVED CHORD"; body="Keep the notes and name in this pad?"; break;
    case MODAL_PRESET: title="SAVE PRESET"; body=ui->name_input; break;
    case MODAL_OVERWRITE: title="OVERWRITE PERSONAL PRESET"; body="Choose the preset to replace."; break;
    case MODAL_PATCH: title="EDITED TIMBRE"; body="Replace the edited timbre on this track?"; break;
    case MODAL_DELETE:
        title=ui->pending_action==1 ? "DELETE CHORD" : "REMOVE SECTION";
        body=ui->pending_action==1 ? "Clear the saved pad?" : "Remove this row from the song?";
        break;
    default: return;
    }
    frame(p,7,8,p->w-14,220,CARD,p->color);
    fit(p,16,20,p->w-32,title,p->color,false);
    if (ui->modal==MODAL_PRESET) {
        char identity[48];
        snprintf(identity,sizeof identity,"%s   /   TRACK %c",part(ui)->engine==ANALOG?"ANALOG":"DRUM-X",'A'+ui->selected);
        fit(p,16,46,p->w-32,identity,MUTED,false);
        if (button(p,16,72,p->w-32,31,body,true)) text_begin(ui,TEXT_PRESET,body,MODAL_PRESET);
        if (button(p,16,117,130,29,"SAVE AS NEW",false)) write_preset(ui,-1,false);
        if (button(p,152,117,152,29,"OVERWRITE",false)) {
            ui->preset_target=-1;
            bottom(ui)->preset_base=0;
            ui->modal=MODAL_OVERWRITE;
        }
    } else {
        fit(p,16,48,p->w-32,body,INK,false);
        if (ui->modal==MODAL_OVERWRITE) {
            View *view=bottom(ui);
            for (int i=0;i<8;i++) {
                int target=i+view->preset_base;
                const char *name=ui->presets[part(ui)->engine][target].name;
                if (*name && button(p,16+i%2*144,68+i/2*23,138,21,name,ui->preset_target==target))
                    ui->preset_target=target;
            }
            if (button(p,16,165,32,23,"<",false)) view->preset_base=0;
            if (button(p,51,165,32,23,">",false)) view->preset_base=8;
            if (ui->preset_target>=0 && button(p,97,165,126,23,"CONFIRM REPLACE",true)) {
                const char *old=ui->presets[part(ui)->engine][ui->preset_target].name;
                if (find_preset(ui,part(ui)->engine,ui->name_input)>=0 && strcmp(old,ui->name_input))
                    snprintf(ui->name_input,NAME_BYTES,"%s",old);
                write_preset(ui,ui->preset_target,false);
            }
        } else if (ui->modal==MODAL_DIRTY || ui->modal==MODAL_CHORD) {
            Modal modal=ui->modal;
            bool save=button(p,16,92,110,29,"SAVE",true);
            bool drop=button(p,133,92,110,29,"DISCARD",false);
            if (save || drop) {
                if (modal==MODAL_CHORD) {
                    if (save) chord_commit(ui); else chord_begin(ui);
                    chord_exit(ui,(Page)ui->pending_action,ui->pending_id);
                } else if (drop) start_project(ui,ui->pending_action,ui->pending_id);
                else {
                    if (ui->chord_dirty) chord_commit(ui);
                    if (ui->project_id<0) text_begin(ui,TEXT_SAVE,ui->song->title,MODAL_NONE);
                    else if (store_project(ui,ui->project_id,song_title(ui->song)))
                        start_project(ui,ui->pending_action,ui->pending_id);
                }
            }
        } else if (button(p,16,93,108,30,"CONFIRM",true)) {
            Modal was=ui->modal;
            ui->modal=MODAL_NONE;
            if (was==MODAL_PATCH) load_preset(ui,ui->preset_target);
            else if (ui->pending_action==1) {
                ui->chord_edit=(ChordPad){0};
                chord_commit(ui);
            } else section_delete(ui);
        }
    }
    if (button(p,p->w-102,196,86,25,"CANCEL",false)) modal_cancel(ui);
    if (ui->status_frames) fit(p,16,200,p->w-124,ui->status,MUTED,false);
}
