import os, subprocess, re, shutil
from pathlib import Path
from gi.repository import Gdk, Gtk, GLib
from idiomas import tr

MASK = 1 | 4 | 8 | 64

def mods(state):
    return int(state) & MASK | (64 if state & Gdk.ModifierType.SUPER_MASK else 0)

def name(key, mask):
    return Gtk.accelerator_name(key, Gdk.ModifierType(mask & ~64 | (int(Gdk.ModifierType.SUPER_MASK) if mask & 64 else 0)))

def label(key, mask):
    return Gtk.accelerator_get_label(key, Gdk.ModifierType(mask & ~64 | (int(Gdk.ModifierType.SUPER_MASK) if mask & 64 else 0)))

def xf(*args):
    p = subprocess.run(['xfconf-query','-c','xfce4-keyboard-shortcuts',*args],capture_output=True,text=True)
    if p.returncode: raise OSError(tr('No se pudo consultar o modificar el atajo de XFCE.'))
    return p.stdout.strip()

def bindings():
    result = {}
    for line in xf('-lv').splitlines():
        match = re.match(r'^/(commands|xfwm4)/custom/([^/\s]+)\s+(.+)$',line)
        if match:
            domain,acc,cmd = match.groups()
            key,state = Gtk.accelerator_parse(acc)
            if key:
                result[(key,mods(state))] = ('/'+domain+'/custom/'+acc,cmd)
    return result

def capture(parent,mouse):
    dialog = Gtk.Dialog(title=tr('Capturar atajo'),transient_for=parent,modal=True)
    dialog.set_default_size(420,155)
    text = tr('Pulsa un botón lateral o central del ratón.') if mouse else tr('Pulsa una combinación de teclas.')
    hint = Gtk.Label(label=text+'\n'+tr('Esc para cancelar.'),margin=20,justify=Gtk.Justification.CENTER)
    dialog.get_content_area().pack_start(hint,True,True,0)
    dialog.add_events(Gdk.EventMask.BUTTON_PRESS_MASK)
    result = []
    def event(w,e):
        if e.type == Gdk.EventType.KEY_PRESS and e.keyval == Gdk.KEY_Escape:
            dialog.response(Gtk.ResponseType.CANCEL)
        elif mouse and e.type == Gdk.EventType.BUTTON_PRESS:
            if e.button != 2 and not 8 <= e.button <= 32:
                hint.set_text(tr('Usa un botón lateral o central. Esc para cancelar.'))
                return True
            result.append((e.button,mods(e.state)))
        elif not mouse and e.type == Gdk.EventType.KEY_PRESS:
            if e.is_modifier: return True
            key,mask = Gdk.keyval_to_lower(e.keyval),mods(e.state)
            if not (mask & (4|8|64) or Gdk.KEY_F1 <= key <= Gdk.KEY_F35 or Gdk.keyval_name(key).startswith('XF86')):
                hint.set_text(tr('Usa Ctrl, Alt, Super o una tecla de función. Esc para cancelar.'))
                return True
            result.append((key,mask))
        if result: dialog.response(Gtk.ResponseType.OK)
        return True
    dialog.connect('key-press-event',event)
    dialog.connect('button-press-event',event)
    dialog.show_all()
    seat = dialog.get_display().get_default_seat()
    grabbed = []
    def grab():
        status = seat.grab(dialog.get_window(),Gdk.SeatCapabilities.KEYBOARD|Gdk.SeatCapabilities.POINTER,False,None,None,None,None)
        if status == Gdk.GrabStatus.NOT_VIEWABLE:
            return True
        grabbed.append(status)
        if status != Gdk.GrabStatus.SUCCESS:
            dialog.response(Gtk.ResponseType.CANCEL)
        return False
    source = GLib.timeout_add(25,grab)
    timer = GLib.timeout_add_seconds(15,lambda: (dialog.response(Gtk.ResponseType.CANCEL),True)[1])
    try: dialog.run()
    finally:
        GLib.source_remove(timer)
        if not grabbed: GLib.source_remove(source)
        elif grabbed[0] == Gdk.GrabStatus.SUCCESS: seat.ungrab()
        dialog.destroy()
    if grabbed and grabbed[0] != Gdk.GrabStatus.SUCCESS:
        raise OSError(tr('No se pudo iniciar la captura. Cierra otros menús e inténtalo de nuevo.'))
    return result[0] if result else None

class Shortcuts(Gtk.Box):
    def __init__(self,parent,root,atomic):
        super().__init__(orientation=Gtk.Orientation.VERTICAL,spacing=12,margin=18)
        self.win,self.atomic = parent,atomic
        self.launch = str(root/'iniciar')
        self.helper = str(root/'build/skippy-xd')
        self.file = Path(os.getenv('XDG_CONFIG_HOME') or Path.home()/'.config')/'autostart/skippy-deq.desktop'
        self.rows = []
        for mouse,title in enumerate(['Teclado','Ratón']):
            self.pack_start(Gtk.Label(label=tr(title),xalign=0),False,False,0)
            row = Gtk.Box(spacing=8)
            self.pack_start(row,False,False,0)
            value = Gtk.Label(xalign=0,hexpand=True)
            row.add(value)
            for remove,s in enumerate(['Capturar…','Quitar']):
                button = Gtk.Button(label=tr(s))
                button.connect('clicked',self.action,mouse,remove)
                row.add(button)
            self.rows.append((value,button))
        self.autostart = Gtk.CheckButton(label=tr('Iniciar Skippy-XD al iniciar sesión'))
        self.pack_start(Gtk.Label(label=tr('Pulsa Guardar para aplicar los atajos. Puedes combinar un botón lateral o central con Ctrl, Alt, Mayús o Super. El botón elegido deja de realizar su acción habitual.'),wrap=True,max_width_chars=54,xalign=0),False,False,0)
        try:
            self.key = next(((k,path) for k,(path,v) in bindings().items() if v == self.launch and path.startswith('/commands/')),None)
        except OSError:
            self.key = None
            self.rows[0][0].set_text(tr('XFCE no disponible'))
            self.rows[0][0].get_parent().set_sensitive(False)
        self.mouse = self.read_mouse()
        self.start = self.read_start()
        self.autostart.set_active(self.start)
        self.autostart.connect('toggled',self.win.changed)
        self.pending = [self.key[0] if self.key else None,self.mouse]
        self.refresh()

    def read_start(self):
        return self.file.exists() and 'Hidden=true' not in self.file.read_text().splitlines()

    def read_mouse(self):
        if self.file.exists():
            m = re.search(r'^X-DeQ-Button=(\d+),(\d+)$',self.file.read_text(),re.M)
            if m: return tuple(map(int,m.groups()))

    @property
    def dirty(self):
        return self.pending != [self.key[0] if self.key else None,self.mouse] or self.autostart.get_active()!=self.start

    def refresh(self):
        for i,(value,button) in enumerate(self.rows):
            if not value.get_parent().get_sensitive(): continue
            new = self.pending[i]
            value.set_text((self.mouse_label if i else label)(*new) if new else tr('Sin asignar'))
            button.set_sensitive(bool(new))

    def mouse_label(self,b,m):
        return '+'.join([s for flag,s in [(4,'Ctrl'),(8,'Alt'),(1,tr('Mayús')),(64,'Super')] if m&flag]+[tr('Botón')+' '+str(b)])

    def action(self,button,mouse,remove):
        try:
            new = None if remove else capture(self.win,mouse)
            if not new and not remove: return
            if not mouse and new and new in bindings() and not (self.key and new == self.key[0]):
                raise ValueError(tr('XFCE ya tiene asignado ese atajo. Elige otro.'))
            self.pending[mouse] = new
            self.refresh()
            self.win.changed()
        except (OSError,ValueError) as e:
            self.win.message(str(e))

    def apply(self):
        key,mouse = self.pending
        old = self.key[0] if self.key else None
        start = self.autostart.get_active()
        if (mouse != self.mouse or start != self.start) and (self.read_mouse() != self.mouse or self.read_start() != self.start):
            raise ValueError(tr('El atajo ha cambiado. Vuelve a intentarlo.'))
        if key != old:
            self.set_key(key)
            self.key = (key,'/commands/custom/'+name(*key)) if key else None
        try:
            if mouse != self.mouse:
                self.set_mouse(mouse)
                self.mouse = mouse
                self.start = self.read_start()
            elif start != self.start:
                self.atomic(self.file,self.desktop(*(mouse or (0,0))))
                self.start = start
        except Exception:
            if key != old:
                self.set_key(old)
                self.key = (old,'/commands/custom/'+name(*old)) if old else None
            raise

    def set_key(self,new):
        current = bindings()
        if new in current: raise ValueError(tr('XFCE ya tiene asignado ese atajo. Elige otro.'))
        old = self.key
        if old and current.get(old[0]) != (old[1],self.launch):
            raise ValueError(tr('El atajo ha cambiado. Vuelve a intentarlo.'))
        if new:
            path = '/commands/custom/'+name(*new)
            xf('-p',path,'-n','-t','string','-s',self.launch)
        if old:
            try: xf('-p',old[1],'-r')
            except OSError:
                if new: xf('-p',path,'-r')
                raise

    def set_mouse(self,new):
        if self.file.exists() and 'X-DeQ-Session=true' not in self.file.read_text().splitlines():
            raise ValueError(tr('Ya existe una entrada de inicio diferente.'))
        b,m = new or (0,0)
        cmd = [self.helper,'--session',str(b),str(m),self.launch]
        # Keep the grab alive when the settings application's service exits.
        if shutil.which('systemd-run') and Path('/run/user/'+str(os.getuid())+'/systemd/private').exists():
            cmd = ['systemd-run','--user','--scope','--quiet','--',*cmd]
        data = self.desktop(b,m)
        previous = self.file.read_bytes() if self.file.exists() else None
        self.atomic(self.file,data)
        try:
            p = subprocess.Popen(cmd,stdout=subprocess.PIPE,start_new_session=True,stderr=subprocess.DEVNULL,stdin=subprocess.DEVNULL)
            with p.stdout:
                if p.stdout.readline()!=b'READY\n':
                    p.wait()
                    raise ValueError(tr('No se pudo reservar el botón. Pausa el otro programa del ratón o elige otro botón.'))
            GLib.child_watch_add(p.pid,lambda pid,status: setattr(p,'returncode',os.waitstatus_to_exitcode(status)))
        except Exception:
            if previous is None: self.file.unlink(missing_ok=True)
            else: self.atomic(self.file,previous)
            raise


    def desktop(self,b,m):
        cmd = [self.helper,'--session',str(b),str(m),self.launch]
        line = ' '.join('"'+x.replace('%','%%').replace('"','\\"')+'"' for x in cmd)
        data = f'[Desktop Entry]\nType=Application\nHidden={str(not self.autostart.get_active()).lower()}\nName=Skippy-XD\nX-DeQ-Session=true\nExec={line}\n'
        if b: data += f'X-DeQ-Button={b},{m}\n'
        return data.encode()
