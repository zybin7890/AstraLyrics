"""Exercise the real Qt D-Bus backend without any media or existing sessions."""
import os
import subprocess
import sys
import time

if len(sys.argv) != 2 or not os.path.isfile(sys.argv[1]):
    raise SystemExit("Usage: python3 mpris_fixture.py ./build/media/test_media")
if os.environ.get("ASTRA_PRIVATE_BUS") != "yes":
    os.environ["ASTRA_PRIVATE_BUS"] = "yes"
    os.execvp("dbus-run-session", ["dbus-run-session", "--", sys.executable,
                                   os.path.realpath(__file__), os.path.realpath(sys.argv[1])])

import dbus
import dbus.service
from dbus.mainloop.glib import DBusGMainLoop
from gi.repository import GLib

DBusGMainLoop(set_as_default=True)
bus = dbus.SessionBus()
name = dbus.service.BusName("org.mpris.MediaPlayer2.spotify", bus=bus, do_not_queue=True)
PROPERTIES = "org.freedesktop.DBus.Properties"
PLAYER = "org.mpris.MediaPlayer2.Player"


class Player(dbus.service.Object):
    def __init__(self):
        super().__init__(name, "/org/mpris/MediaPlayer2")
        self.number = 1
        self.playing = True
        self.base = 1_000_000
        self.when = time.monotonic()

    def pos(self):
        return self.base + (int((time.monotonic()-self.when)*1e6) if self.playing else 0)

    def path(self):
        return "/com/spotify/track/" + str(self.number).zfill(22)

    @dbus.service.method(PROPERTIES, in_signature="s", out_signature="a{sv}")
    def GetAll(self, interface):
        assert interface == PLAYER
        title = "AstraFixture" if self.number == 1 else "AstraFixture2"
        return {
            "Metadata": dbus.Dictionary({
                "xesam:title": title, "xesam:artist": dbus.Array(["Test source"], signature="s"),
                "xesam:album": "Demo", "mpris:trackid": dbus.ObjectPath(self.path()),
                "mpris:length": dbus.Int64(60_000_000)},signature="sv"),
            "Position": dbus.Int64(self.pos()), "Rate": 1.0,
            "PlaybackStatus": "Playing" if self.playing else "Paused",
            **{key: True for key in ["CanControl","CanPause","CanPlay","CanSeek","CanGoNext","CanGoPrevious"]}
        }

    @dbus.service.method(PLAYER)
    def PlayPause(self):
        self.base = self.pos()
        self.when = time.monotonic()
        self.playing = not self.playing

    @dbus.service.method(PLAYER, in_signature="ox")
    def SetPosition(self, track, position):
        assert str(track) == self.path() and position == 26_000_000
        self.base = int(position)
        self.when = time.monotonic()

    @dbus.service.method(PLAYER)
    def Next(self):
        self.number = 2

    @dbus.service.method(PLAYER)
    def Previous(self):
        self.number = 1


instance = Player()
loop = GLib.MainLoop()
env = dict(os.environ, ASTRA_MEDIA_FIXTURE="1")
p = subprocess.Popen([sys.argv[1], "session"], env=env)
def status():
    if p.poll() is None:
        return True
    loop.quit()
    return False
GLib.timeout_add(80, status)
loop.run()
raise SystemExit(p.returncode)
