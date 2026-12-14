"""Exercise the actual shared library through the CLAP ABI in a fresh process."""
import ctypes as c
from pathlib import Path
import sys

ptr, string, uint = c.c_void_p, c.c_char_p, c.c_uint32
fn = c.CFUNCTYPE
version = uint * 3

class Entry(c.Structure):
    _fields_ = [('version',version),('init',fn(c.c_bool,string)),('deinit',fn(None)),('factory',fn(ptr,string))]

class Factory(c.Structure):
    _fields_ = [('count',fn(uint,ptr)),('descriptor',fn(ptr,ptr,uint)),('create',fn(ptr,ptr,ptr,string))]

class Host(c.Structure):
    _fields_ = [('version',version),('name',string),('vendor',string),('url',string),('release',string),
                ('get',fn(ptr,ptr,string)),('restart',fn(None,ptr)),('process',fn(None,ptr)),('callback',fn(None,ptr))]

class Plugin(c.Structure):
    _fields_ = [('descriptor',ptr),('data',ptr),('init',fn(c.c_bool,ptr)),('destroy',fn(None,ptr)),
                ('processing',ptr*6),('extension',fn(ptr,ptr,string)),('main',fn(None,ptr))]

path=Path('dist/TankProMIDI.clap').resolve()
lib=c.CDLL(str(path/'Contents/MacOS/TankProMIDI' if sys.platform=='darwin' else path))
entry=Entry.in_dll(lib,'clap_entry')
assert entry.init(bytes(path))
try:
    factory=Factory.from_address(entry.factory(b'clap.plugin-factory'))
    assert factory.count(c.byref(factory))==1
    host=Host(version(1,2,0),b'Smoke test',b'Tank Pro MIDI',b'',b'1',
              fn(ptr,ptr,string)(lambda *_:None),*[fn(None,ptr)(lambda *_:None) for _ in range(3)])
    address=factory.create(c.byref(factory),c.byref(host),b'com.kristjankruuspriv.tank-pro-midi')
    assert address
    plugin=Plugin.from_address(address)
    try:
        assert plugin.init(address)
        params=plugin.extension(address,b'clap.params')
        assert params and fn(uint,ptr).from_address(params)(address)==653
        gui=plugin.extension(address,b'clap.gui')
        api={'darwin':b'cocoa','win32':b'win32','linux':b'x11'}[sys.platform]
        assert gui and fn(c.c_bool,ptr,string,c.c_bool).from_address(gui)(address,api,False)
        print('CLAP loaded with 653 parameters and',api,'editor')
    finally:
        plugin.destroy(address)
finally:
    entry.deinit()
