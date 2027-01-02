"""Exercise the installed preferences with a disposable profile."""
import os
import runpy
import sys
import tempfile
from pathlib import Path

root = Path(sys.argv[1] if len(sys.argv)>1 else '/usr/lib/skippy-xd-deq').resolve()
sys.path.insert(0,str(root))
with tempfile.TemporaryDirectory() as tmp:
    os.environ['XDG_CONFIG_HOME'] = tmp
    d = runpy.run_path(str(root/'ajustes'),run_name='test_settings')
    app = d['Gtk'].Application()
    app.register(None)
    w = d['Settings'](app)
    w.show_all()
    assert d['tr']('Escritorios') in d['PAGES']
    enabled,axis,effect,speed,buffer,bounce,indicator,size = [
        w.items['deq.swipe'+k][0] for k in
        ('Enabled','Axis','Effect','Speed','Buffer','Bounce','Indicator','Size')]
    assert enabled.get_active() and buffer.get_active() and bounce.get_active()
    assert effect.get_active_id()=='2' and axis.get_active_id()=='0'
    assert indicator.get_active_id()=='2' and size.get_value()==150
    assert isinstance(speed,d['Gtk'].Scale) and speed.get_value()==100
    assert (speed.get_adjustment().get_lower(),speed.get_adjustment().get_upper())==(50,120)
    for value,expected in [(10,50),(200,120),(107,107)]:
        speed.set_value(value)
        assert speed.get_value()==expected
        w.load(w.render())
        assert speed.get_value()==expected
    def fail(*args):
        raise AssertionError(args)
    w.message = fail
    for value in ('0','1','2'):
        for widget in (axis,effect,indicator):
            widget.set_active_id(value)
        assert buffer.get_sensitive()==(value=='2')
        assert size.get_sensitive()==(value!='0')
        bounce.set_active(False)
        speed.set_value(115)
        w.write(None)
        w.load(d['FILE'].read_bytes())
        assert all(widget.get_active_id()==value for widget in (axis,effect,indicator))
        assert not bounce.get_active() and speed.get_value()==115
    effect.set_active_id('3')
    assert buffer.get_sensitive()
    w.write(None)
    w.load(d['FILE'].read_bytes())
    assert effect.get_active_id()=='3'
    enabled.set_active(False)
    assert not any(widget.get_sensitive() for widget in (axis,effect,speed,buffer,bounce,indicator,size))
    w.write(None,True)
    assert w.data==d['BASE'] and enabled.get_active() and bounce.get_active()
    w.destroy()
