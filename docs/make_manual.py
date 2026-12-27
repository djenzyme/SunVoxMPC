#!/usr/bin/env python3
"""Makes launcher/MANUAL.pdf. Needs reportlab and the Liberation Sans fonts."""
import os
from reportlab.lib.pagesizes import A4
from reportlab.lib.units import mm
from reportlab.lib import colors
from reportlab.lib.styles import ParagraphStyle
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.platypus import BaseDocTemplate, PageTemplate, Frame, Paragraph, Spacer, Table, TableStyle, KeepTogether, Flowable, CondPageBreak
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VERSION = open(os.path.join(ROOT, 'VERSION')).read().strip()
F = '/usr/share/fonts/truetype/liberation/LiberationSans-'
for n, f in (('S', 'Regular'), ('SB', 'Bold'), ('SI', 'Italic')): pdfmetrics.registerFont(TTFont(n, F + f + '.ttf'))
pdfmetrics.registerFontFamily('S', normal='S', bold='SB', italic='SI', boldItalic='SB')
G, DARK, LINE, PALE = colors.HexColor('#1F7A3D'), colors.HexColor('#0B1F12'), colors.HexColor('#C9D6CD'), colors.HexColor('#EEF5F0')
B = ParagraphStyle('b', fontName='S', fontSize=11, leading=15.5, spaceAfter=6, textColor=colors.HexColor('#1A1A1A'))
C = ParagraphStyle('c', parent=B, spaceAfter=0, leading=14.5)
H = ParagraphStyle('h', parent=B, fontName='SB', fontSize=15, leading=19, spaceBefore=13, spaceAfter=6, textColor=G)
L = ParagraphStyle('l', parent=B, leftIndent=16, bulletIndent=2, spaceAfter=3)
W = A4[0] - 40 * mm

class Screen(Flowable):
    """The screenshot with numbered marks (positions in screen pixels, 1280 x 800)."""
    marks = [(24, 62, 1), (640, 60, 2), (620, 230, 3), (480, 372, 4), (1160, 455, 5), (180, 560, 6), (900, 540, 7), (560, 624, 8), (900, 710, 9)]
    def __init__(self): super().__init__(); self.width, self.height = W, W * 800 / 1280
    def draw(self):
        c, k = self.canv, self.width / 1280
        c.drawImage(os.path.join(ROOT, 'docs', 'screen.png'), 0, 0, self.width, self.height)
        for x, y, n in self.marks:
            px, py = x * k, self.height - y * k
            c.setFillColor(colors.HexColor('#FFD21E')); c.setStrokeColor(DARK); c.setLineWidth(1); c.circle(px, py, 8, fill=1)
            c.setFillColor(DARK); c.setFont('SB', 10); c.drawCentredString(px, py - 3.5, str(n))

def P(t, s=B): return Paragraph(t, s)
def steps(*t): return [Paragraph(x, L, bulletText=f'{i}.') for i, x in enumerate(t, 1)]
def bullets(*t): return [Paragraph(x, L, bulletText='\u2022') for x in t]
def table(rows, w, head=True):
    t = Table([[P(f'<b>{c}</b>' if head and i == 0 else c, C) for c in r] for i, r in enumerate(rows)], colWidths=[x * W for x in w], repeatRows=1 if head else 0)
    st = [('VALIGN', (0, 0), (-1, -1), 'TOP'), ('LINEBELOW', (0, 0), (-1, -1), .5, LINE), ('TOPPADDING', (0, 0), (-1, -1), 3.5), ('BOTTOMPADDING', (0, 0), (-1, -1), 4.5), ('LEFTPADDING', (0, 0), (-1, -1), 5)]
    if head: st.append(('BACKGROUND', (0, 0), (-1, 0), PALE))
    t.setStyle(TableStyle(st)); return t
def section(title, *body): return [CondPageBreak(45 * mm), P(title, H), *body]
def page(c, d):
    c.saveState(); c.setFont('S', 9); c.setFillColor(colors.HexColor('#5A6A5F'))
    c.drawString(20 * mm, 11 * mm, f'SunVox for MPC {VERSION}'); c.drawRightString(A4[0] - 20 * mm, 11 * mm, str(d.page)); c.restoreState()

s = []
s += [P('SunVox for MPC', ParagraphStyle('t', parent=H, fontSize=26, leading=31, spaceBefore=0, spaceAfter=2)),
      P(f'Launcher manual, {VERSION}. SunVox 2.1.4d by Alexander Zolotov, running full screen on a standalone Akai MPC.'),
      P('This manual covers what the launcher adds. For SunVox itself, see the manual at warmplace.ru/soft/sunvox.')]
s += section('Which MPCs', table([
    ['Model', 'Status'],
    ['MPC Live III', 'Tested, works well'],
    ['MPC One (first generation)', 'Tested, works. Heavy projects can be too much for its processor'],
    ['One+, Live, Live II, X, Key 61, Key 37 (first generation)', 'Same version as the MPC One, not tested'],
    ['XL, One and Key 37 (second generation)', 'Not tested'],
    ['Force', 'Not supported']], (.52, .48)))
s += section('Install', *steps(
    'Copy the folders <b>Launchers</b> and <b>SunVox</b> to the top level of the MPC\u2019s SD card. If they already exist, merge them.',
    'On the MPC (software 3.11 or later): <b>Preferences &gt; Enhancements</b>, switch on <b>Enable Enhancements</b>. Launchers must be ticked.'),
    P('To update, copy the new folders over the old ones. Your settings and projects stay.'))
s += section('Start and quit', *bullets(
    '<b>Save your MPC project first.</b> The MPC software is stopped while SunVox runs, and unsaved changes are lost.',
    'Open the mode menu, go to the last page and press <b>SunVox</b>. It checks itself first, so it takes a few seconds.',
    'To quit, hold <b>STOP for 1 second</b>, or use SunVox\u2019s menu &gt; Exit. The MPC software comes back by itself.',
    'If SunVox does not react, keep holding STOP: after 6 seconds it is closed by force, and unsaved work can be lost.',
    'The project you had open, saved or not, is there again at the next start. Still save it properly.'))
s += section('The screen', Screen(), Spacer(1, 6), table([
    ['1', 'SunVox menu: load, save, preferences, exit', '6', 'Settings of the selected module'],
    ['2', 'Recorder: red box with the time, only while it records', '7', 'Modules and their connections'],
    ['3', 'Pattern editor', '8', 'Bar with clock and processor load; drag to resize'],
    ['4', 'Keyboard', '9', 'Timeline (arrangement)'],
    ['5', 'Volume, record, play, stop; drag the bar to resize', '', '']], (.06, .46, .06, .42), head=False),
    Spacer(1, 6), P('Touch works as in SunVox on a tablet, with several fingers. A keyboard appears when you type a name. '
    'For more room, switch off <b>Preferences &gt; Timeline &gt; Show timeline</b>; the button at the top right of the lower panel then switches between modules and timeline.'))
s += section('Pads', P('The 16 pads are a MIDI keyboard with velocity. Pad 1 is C5 and each pad is a semitone higher. The <b>-</b> and <b>+</b> buttons move the pads by an octave. '
    'On the Live III every C is brightest and the black keys of a piano are dim; on other models the pads stay dark.'),
    P('To write notes into a pattern, switch on edit mode with <b>REC</b>, then play the pads.'))
s += section('Buttons on all models', table([
    ['Button', 'What it does', 'With SHIFT held'],
    ['PLAY', 'Play or stop', 'Record live, start or stop'],
    ['PLAY START', 'Play from the beginning', 'Play from the cursor'],
    ['STOP', 'Stop; again: reset the sound engine. Hold 1 second: quit', 'Go to the beginning'],
    ['REC', 'Edit mode on or off', '<b>WAV recorder, start or stop</b>'],
    ['OVERDUB', 'Record live, start or stop', ''],
    ['LOCATE', 'Go to the beginning', ''],
    ['UNDO', 'Undo', 'Redo'],
    ['STEP &lt; &gt;', 'Cursor left, right', 'Select'],
    ['BAR &lt;&lt; &gt;&gt;', 'Page up, down', ''],
    ['Data wheel', 'Cursor up, down. Press: Enter', 'Select'],
    ['ERASE', 'Delete', ''],
    ['- / +', 'Octave of the pads', ''],
    ['SHIFT', 'SunVox\u2019s Shift key: hold it and drag from one module to another to connect them', '']], (.18, .5, .32)))
s += section('Buttons that differ', table([
    ['', 'MPC Live III', 'MPC One and older models'],
    ['Load', 'LOAD', 'BROWSE'],
    ['Save', 'SAVE', 'SHIFT + BROWSE'],
    ['Play the current pattern', 'LOOP', 'On the screen'],
    ['Copy, delete', 'Step 9, ERASE', 'COPY, DELETE']], (.32, .34, .34)), Spacer(1, 6),
    P('<b>Step buttons on the Live III:</b> 1 to 8 set the octave of the on-screen keyboard, 9 copy, 10 paste, 11 cut, 12 select all, 13 mute, 14 solo, 15 bypass, 16 unmute all.'))
s += section('Recording to WAV', P('The recorder writes exactly what SunVox plays, ready to use as a sample or loop in the MPC software.'), *steps(
    'Press <b>SHIFT + REC</b>. If SunVox is silent, the recorder waits (blinking dot) and starts on the first sound. If something is playing, it starts at once.',
    'Press <b>PLAY START</b>, or play the pads.',
    'Press <b>SHIFT + REC</b> again, or tap the red box, to stop.'),
    P('The files are in <b>SunVox/Recordings</b> on the card: SunVox_001.wav, SunVox_002.wav and so on, 16-bit, 44.1 kHz, stereo. '
      'Load them in the MPC\u2019s browser. Quitting while it records finishes the file.'))
s += section('MIDI, keyboards and sound', *bullets(
    'MIDI keyboards on USB or the MIDI sockets play SunVox together with the pads. They can be plugged in at any time.',
    'USB computer keyboards and mice should work too, but have not been tested on an MPC.',
    'Sound comes from outputs 1/2. In <b>Preferences &gt; Audio</b>, leave the device as it is.',
    'If the sound crackles, raise the buffer in <b>Preferences &gt; Audio</b> to 1024 or 2048.',
    'Sampling from the MPC\u2019s inputs is set up but has not been tested. The Q-Links do nothing yet.'))
s += section('Files', table([
    ['On the card', 'What it is'],
    ['SunVox/', 'Your projects, and SunVox\u2019s examples, instruments, effects and curves'],
    ['SunVox/Recordings/', 'WAV files from the recorder'],
    ['Launchers/SunVox/', 'The launcher, this manual and the settings file run.sh'],
    ['Launchers/SunVox/home/', 'SunVox\u2019s own settings. Delete this folder to reset them']], (.36, .64)), Spacer(1, 6),
    P('<b>SunVox can only write to the card it is on.</b> Other drives and the MPC\u2019s own storage are hidden from it. The MPC\u2019s system enforces this, not SunVox. '
      'If the limit can\u2019t be set up, SunVox does not start.'))
s += section('Settings in run.sh', P('Open <b>Launchers/SunVox/run.sh</b> in a plain text editor. The settings are at the top.'), table([
    ['Setting', 'Default', 'Meaning'],
    ['ROTATION', '270', 'Try 90 if the picture is upside down'],
    ['PAD_BASE', '60', 'MIDI note of pad 1 (60 is C5 in SunVox)'],
    ['LOFI', '0', 'First-generation MPCs only: 1 uses SunVox\u2019s lighter 16-bit sound engine, for heavy projects'],
    ['LIGHTS', '1', 'Live III only: 0 switches the pad and button lights off'],
    ['REALTIME', '1', 'Sound gets priority over the picture'],
    ['EXIT_HOLD_MS', '1000', 'How long to hold STOP to quit, in milliseconds'],
    ['LOGS', '0', '1 writes log files, for finding problems']], (.23, .14, .63)))
s += section('If something is wrong', table([
    ['Problem', 'What to do'],
    ['No SunVox tile', 'Check that Enhancements are on and that the folder is Launchers/SunVox on the card'],
    ['It does not start', 'Read PROBLEM.txt in Launchers/SunVox, if there is one'],
    ['Heavy projects break up on an older MPC', 'Set LOFI=1, and raise the buffer. The processor load is shown at the right end of bar 8'],
    ['The screen stays black', 'Hold STOP for 6 seconds. Last resort: hold the power button to switch off. Nothing in the MPC\u2019s own system is changed'],
    ['Something else', 'Set LOGS=1, start SunVox again, and look in Launchers/SunVox/logs']], (.36, .64)))
s += section('Credits', P('SunVox is freeware by Alexander Zolotov (NightRadio), warmplace.ru. The launcher is MIT licensed; SDL is under the zlib licence. '
    'The full texts are in the licenses folder. This project is not connected with the author of SunVox or with Akai.'))
d = BaseDocTemplate(os.path.join(ROOT, 'launcher', 'MANUAL.pdf'), pagesize=A4, leftMargin=20 * mm, rightMargin=20 * mm, topMargin=17 * mm, bottomMargin=19 * mm, title='SunVox for MPC: launcher manual', author='SunVox for MPC')
d.addPageTemplates(PageTemplate(frames=[Frame(20 * mm, 19 * mm, W, A4[1] - 36 * mm, 0, 0, 0, 0)], onPage=page))
d.build(s)
