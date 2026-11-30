"""The M1 blog diagrams as draw.io files (calm palette, matching m0-dependencies.drawio).

Regenerate from this directory with `python m1-diagrams.py .`, then export each .drawio to PNG with draw.io desktop:
    draw.io -x -f png -s 2 -b 16 -o <name>.png <name>.drawio
The .drawio files can also be edited by hand in draw.io; rerunning this script overwrites those edits.
"""
import sys
from xml.sax.saxutils import escape, quoteattr

FONT = "fontColor=#1B1F24;"
BLUE = "fillColor=#EEF4FF;strokeColor=#9DB8F2;"
GRAY = "fillColor=#F2F4F7;strokeColor=#B8C0CC;"
NOTE = "fillColor=#FFF9DB;strokeColor=#E9D58A;"
EDGE = "strokeColor=#8A94A6;fontColor=#5A626E;html=1;labelBackgroundColor=default;defaultLabelBackgroundColor=page;"


class Doc:
    def __init__(self):
        self.cells = []
        self.n = 0

    def id(self, prefix):
        self.n += 1
        return f"{prefix}{self.n}"

    def vertex(self, value, style, x, y, w, h, parent="1", id=None):
        id = id or self.id("v")
        self.cells.append(
            f'<mxCell id="{id}" value={quoteattr(value)} style={quoteattr(style)} vertex="1" parent="{parent}">'
            f'<mxGeometry x="{x}" y="{y}" width="{w}" height="{h}" as="geometry"/></mxCell>')
        return id

    def edge(self, style, source=None, target=None, value="", parent="1", points=None, sp=None, tp=None):
        id = self.id("e")
        st = f' source="{source}"' if source else ""
        tt = f' target="{target}"' if target else ""
        geo = '<mxGeometry relative="1" as="geometry">'
        if sp:
            geo += f'<mxPoint x="{sp[0]}" y="{sp[1]}" as="sourcePoint"/>'
        if tp:
            geo += f'<mxPoint x="{tp[0]}" y="{tp[1]}" as="targetPoint"/>'
        if points:
            geo += '<Array as="points">' + "".join(f'<mxPoint x="{x}" y="{y}"/>' for x, y in points) + "</Array>"
        geo += "</mxGeometry>"
        self.cells.append(
            f'<mxCell id="{id}" value={quoteattr(value)} style={quoteattr(style)} edge="1" parent="{parent}"{st}{tt}>{geo}</mxCell>')
        return id

    def write(self, path, name):
        body = "".join(self.cells)
        xml = (f'<mxfile><diagram name={quoteattr(name)}><mxGraphModel adaptiveColors="auto"><root>'
               f'<mxCell id="0"/><mxCell id="1" parent="0"/>{body}</root></mxGraphModel></diagram></mxfile>\n')
        with open(path, "w", encoding="utf-8", newline="\n") as f:
            f.write(xml)


# ---------------------------------------------------------------- structure (UML class diagram)

CLASS = ("swimlane;fontStyle=1;align=center;verticalAlign=top;childLayout=stackLayout;horizontal=1;startSize=26;"
         "horizontalStack=0;resizeParent=1;resizeParentMax=0;resizeLast=0;collapsible=0;marginBottom=0;html=1;"
         "fontSize=14;" + BLUE + FONT)
ROW = ("text;strokeColor=none;fillColor=none;align=left;verticalAlign=top;spacingLeft=6;spacingRight=4;overflow=hidden;"
       "rotatable=0;points=[[0,0.5],[1,0.5]];portConstraint=eastwest;html=1;fontSize=13;" + FONT)
SEP = ("line;strokeWidth=1;fillColor=none;align=left;verticalAlign=middle;spacingTop=-1;spacingLeft=3;spacingRight=3;"
       "rotatable=0;labelPosition=right;points=[];portConstraint=eastwest;strokeColor=#9DB8F2;html=1;")
GROUP = "swimlane;startSize=26;html=1;fontSize=14;fontStyle=1;"


def uml_class(d, name, x, y, w, attrs=(), methods=(), parent="1"):
    rows_h = 22
    h = 26 + rows_h * len(attrs) + (8 if methods else 0) + rows_h * len(methods)
    if not attrs and not methods:
        h = 30
    cid = d.vertex(escape(name), CLASS, x, y, w, h, parent)
    cy = 26
    for a in attrs:
        d.vertex(escape(a), ROW, 0, cy, w, rows_h, cid)
        cy += rows_h
    if methods:
        d.vertex("", SEP, 0, cy, w, 8, cid)
        cy += 8
        for m in methods:
            d.vertex(escape(m), ROW, 0, cy, w, rows_h, cid)
            cy += rows_h
    return cid


def structure(path):
    d = Doc()
    d.vertex("Vespera: structure at the end of M1",
             "text;html=1;fontSize=20;fontStyle=1;align=center;verticalAlign=middle;", 40, 10, 1060, 40)

    main = d.vertex("<b>main()</b><br><small>game/vespera/main.cpp</small>",
                    "rounded=1;whiteSpace=wrap;html=1;fontSize=16;" + GRAY + FONT, 470, 127, 240, 56)

    core = d.vertex("core", GROUP + "fillColor=#F7F8FA;strokeColor=#D5DAE1;", 40, 60, 320, 190)
    engine = uml_class(d, "Engine", 30, 40, 260, parent=core)
    fixed = uml_class(d, "FixedStep", 30, 90, 260,
                      methods=["+ advance(elapsed_secs): int", "+ alpha(): double"], parent=core)

    plat = d.vertex("platform", GROUP + "fillColor=#F6F9FF;strokeColor=#9DB8F2;", 40, 300, 1020, 320)
    window = uml_class(d, "Window", 60, 40, 340, methods=[
        "+ create(WindowDesc): cc::result<Window>",
        "+ poll_events(InputState&)",
        "+ close_requested(): bool",
        "+ client_size(): vec2i",
        "+ native(): NativeWindow"], parent=plat)
    gamepad = uml_class(d, "Gamepad", 620, 40, 320,
                        methods=["+ poll(GamepadState&, now_secs)"], parent=plat)
    impl_style = "rounded=1;whiteSpace=wrap;html=1;fontSize=14;" + GRAY + FONT
    wimpl = d.vertex("<i>«Win32 or xcb»</i><br><b>Window::Impl</b>",
                     impl_style, 60, 240, 340, 56, plat)
    gimpl = d.vertex("<i>«XInput or evdev»</i><br><b>Gamepad::Impl</b>",
                     impl_style, 620, 240, 320, 56, plat)

    inp = d.vertex("input", GROUP + "fillColor=#F3FAF5;strokeColor=#8BCB9F;", 40, 660, 1020, 580)
    istate = uml_class(d, "InputState", 360, 40, 300, methods=["+ end_step()", "+ release_all()"], parent=inp)
    kb = uml_class(d, "KeyboardState", 20, 190, 280, attrs=["+ m_Keys"], parent=inp)
    mouse = uml_class(d, "MouseState", 360, 190, 300, attrs=[
        "+ m_Position: pos2i", "+ m_Delta: vec2i", "+ m_WheelDelta: float", "+ m_ButtonStates"], parent=inp)
    gstate = uml_class(d, "GamepadState", 700, 190, 300, attrs=[
        "+ m_Connected: bool", "+ m_LeftStick, m_RightStick: vec2f",
        "+ m_LeftTrigger, m_RightTrigger: float", "+ m_Buttons"],
        methods=["+ disconnect()"], parent=inp)
    button = uml_class(d, "ButtonState", 360, 390, 300,
                       attrs=["+ m_Down: bool", "+ m_Pressed: bool", "+ m_Released: bool"],
                       methods=["+ press()", "+ release()", "+ clear_edges()"], parent=inp)

    owns = "edgeStyle=orthogonalEdgeStyle;rounded=1;endArrow=open;endSize=10;" + EDGE
    comp = "edgeStyle=orthogonalEdgeStyle;rounded=1;startArrow=diamondThin;startFill=1;startSize=14;endArrow=none;" + EDGE
    writes = "edgeStyle=orthogonalEdgeStyle;rounded=1;dashed=1;endArrow=open;endSize=10;" + EDGE

    d.edge(owns + "exitX=0;exitY=0.5;entryX=1;entryY=0.5;", main, core, "owns")
    d.edge(owns + "exitX=0.25;exitY=1;entryX=0.5;entryY=0;", main, window, "owns", points=[(530, 275), (270, 275)])
    d.edge(owns, main, gamepad, "owns")
    d.edge(owns + "exitX=1;exitY=0.5;entryX=1;entryY=0.5;jumpStyle=arc;jumpSize=10;", main, istate, "owns",
           points=[(1100, 155), (1100, 739)])

    d.edge(comp, window, wimpl, "cc::unique_ptr", parent=plat)
    d.edge(comp, gamepad, gimpl, "cc::unique_ptr", parent=plat)
    d.edge(writes, wimpl, istate, "writes keys, mouse, focus")
    d.edge(writes + "exitX=0.75;exitY=1;entryX=0.533;entryY=0;", gimpl, gstate, "writes")

    d.edge(comp, istate, kb, parent=inp)
    d.edge(comp, istate, mouse, parent=inp)
    d.edge(comp, istate, gstate, parent=inp)
    d.edge(comp + "entryX=0;entryY=0.5;", kb, button, "one per e_Key", parent=inp)
    d.edge(comp, mouse, button, "3", parent=inp)
    d.edge(comp + "entryX=1;entryY=0.5;", gstate, button, "14", parent=inp)

    d.vertex("◆ owns, by value or through cc::unique_ptr&nbsp;&nbsp;&nbsp;&nbsp;→ owns&nbsp;&nbsp;&nbsp;&nbsp;⇢ writes into it during a poll",
             "text;html=1;fontSize=13;align=left;verticalAlign=middle;whiteSpace=wrap;fontColor=#5A626E;",
             40, 1250, 1020, 30)
    d.write(path, "M1 structure")


# ---------------------------------------------------------------- button latches (UML sequence diagram)

def latches(path):
    d = Doc()
    names = ["OS event queue", "Window::poll_events", "ButtonState (W)", "main loop", "game_step"]
    xs = [40 + i * 230 for i in range(len(names))]
    cx = [x + 85 for x in xs]
    OS, WIN, W, LOOP, GAME = range(5)
    step = 35

    call = "endArrow=block;endFill=1;endSize=8;fontSize=13;verticalAlign=bottom;" + EDGE
    event = "dashed=1;endArrow=open;endSize=8;fontSize=13;verticalAlign=bottom;" + EDGE
    note = "shape=note;size=12;whiteSpace=wrap;html=1;fontSize=13;" + NOTE + FONT

    frame1 = [
        ("msg", LOOP, WIN, "poll_events(input)", call),
        ("msg", OS, WIN, "key down W", event),
        ("msg", WIN, W, "press()", call),
        ("note", W, "down, pressed"),
        ("msg", OS, WIN, "key up W", event),
        ("msg", WIN, W, "release()", call),
        ("note", W, "up, pressed, released"),
        ("note", LOOP, "advance() → 2 steps"),
        ("msg", LOOP, GAME, "step 1", call),
        ("msg", GAME, W, "reads pressed and released", event),
        ("msg", LOOP, W, "end_step() clears the edges", call),
        ("msg", LOOP, GAME, "step 2", call),
        ("msg", GAME, W, "reads no edges", event),
        ("msg", LOOP, W, "end_step()", call),
    ]
    frame2 = [
        ("msg", LOOP, WIN, "poll_events(input)", call),
        ("msg", OS, WIN, "key down W", event),
        ("msg", WIN, W, "press()", call),
        ("note", W, "down, pressed"),
        ("msg", OS, WIN, "key down W (repeat)", event),
        ("msg", WIN, W, "press() ignored while down", call),
        ("note", W, "still down, pressed"),
        ("note", LOOP, "advance() → 1 step"),
        ("msg", LOOP, GAME, "step 1", call),
        ("msg", GAME, W, "reads one press", event),
        ("msg", LOOP, W, "end_step()", call),
    ]

    f1_top = 125
    f1_first = f1_top + 55
    f1_bottom = f1_first + step * (len(frame1) - 1) + 25
    f2_top = f1_bottom + 20
    f2_first = f2_top + 55
    f2_bottom = f2_first + step * (len(frame2) - 1) + 25
    top, bottom = 60, f2_bottom + 20

    d.vertex("Vespera: one key's button latches over two frames",
             "text;html=1;fontSize=20;fontStyle=1;align=center;verticalAlign=middle;", 40, 10, 1100, 40)

    frame = ("shape=umlFrame;whiteSpace=wrap;html=1;width=470;height=26;boundedLbl=1;verticalAlign=middle;"
             "align=left;spacingLeft=8;fontSize=13;fillColor=#F7F8FA;strokeColor=#B8C0CC;swimlaneFillColor=none;" + FONT)

    life = ("shape=umlLifeline;perimeter=lifelinePerimeter;whiteSpace=wrap;html=1;container=0;collapsible=0;"
            "recursiveResize=0;outlineConnect=0;size=44;fontSize=14;fontStyle=1;" + BLUE + FONT)
    for x, n in zip(xs, names):
        d.vertex(escape(n), life, x, top, 170, bottom - top)
    d.vertex("Frame 1: a tap inside one frame, then two catch-up steps", frame, 20, f1_top, 1120, f1_bottom - f1_top)
    d.vertex("Frame 2: W held down, a repeat the Windows way (a second key down)", frame, 20, f2_top, 1120, f2_bottom - f2_top)

    def run(items, y):
        for it in items:
            if it[0] == "msg":
                _, a, b, label, style = it
                d.edge(style, value=escape(label), sp=(cx[a], y), tp=(cx[b], y))
            else:
                _, lane, label = it
                w = 190
                d.vertex(escape(label), note, cx[lane] - w // 2, y - 15, w, 30)
            y += step

    run(frame1, f1_first)
    run(frame2, f2_first)

    d.vertex("solid arrow: a call&nbsp;&nbsp;&nbsp;&nbsp;dashed arrow: an OS event or a read&nbsp;&nbsp;&nbsp;&nbsp;yellow note: the latch state afterwards",
             "text;html=1;fontSize=13;align=left;verticalAlign=middle;whiteSpace=wrap;fontColor=#5A626E;",
             40, bottom + 10, 1100, 30)
    d.write(path, "M1 button latches")



TITLE = "text;html=1;fontSize=20;fontStyle=1;align=center;verticalAlign=middle;"
LEGEND = "text;html=1;fontSize=13;align=left;verticalAlign=middle;whiteSpace=wrap;fontColor=#5A626E;"
STEP = "rounded=1;whiteSpace=wrap;html=1;fontSize=14;" + BLUE + FONT
CODE = "rounded=1;whiteSpace=wrap;html=1;fontSize=14;fontFamily=Courier New;" + BLUE + FONT
DECISION = "rhombus;whiteSpace=wrap;html=1;fontSize=14;fillColor=#FFF6E0;strokeColor=#E8C36A;" + FONT
TERMINAL = "rounded=1;arcSize=50;whiteSpace=wrap;html=1;fontSize=14;fillColor=#E7F6EC;strokeColor=#8BCB9F;" + FONT
MISTAKE = "shape=note;size=12;whiteSpace=wrap;html=1;fontSize=13;align=left;spacingLeft=8;fillColor=#FFF0E5;strokeColor=#F0B48A;" + FONT
FLOW = "edgeStyle=orthogonalEdgeStyle;rounded=1;endArrow=block;endFill=1;endSize=8;fontSize=13;" + EDGE
LINK = "endArrow=none;dashed=1;strokeColor=#F0B48A;html=1;"


def main_loop(path):
    d = Doc()
    d.vertex("Vespera: the main loop, in order", TITLE, 40, 10, 1120, 40)

    mx, mw = 300, 260   # main column
    cx = mx + mw // 2
    start = d.vertex("start", TERMINAL, cx - 70, 60, 140, 40)
    close = d.vertex("close requested?", DECISION, cx - 100, 130, 200, 80)
    now = d.vertex("now = steady clock", CODE, mx, 250, mw, 50)
    pollw = d.vertex("window.poll_events(input)", CODE, mx, 330, mw, 50)
    pollg = d.vertex("gamepad.poll(input.m_Gamepad, now)", CODE, mx - 30, 410, mw + 60, 50)
    adv = d.vertex("n = stepper.advance(now - previous)", CODE, mx - 30, 490, mw + 60, 50)
    steps = d.vertex("steps left?", DECISION, cx - 100, 570, 200, 80)
    game = d.vertex("game_step(input)", CODE, mx, 690, mw, 50)
    endstep = d.vertex("input.end_step()", CODE, mx, 770, mw, 50)

    bx, bw = 640, 230   # branch column
    exit0 = d.vertex("exit with code 0", TERMINAL, bx, 150, 190, 40)
    prev = d.vertex("previous = now", CODE, bx, 585, bw, 50)
    sleep = d.vertex("sleep(step × (1 − alpha))", CODE, bx, 680, bw, 50)

    d.edge(FLOW, start, close)
    d.edge(FLOW + "fontColor=#1E7F3E;", close, now, "no")
    d.edge(FLOW + "fontColor=#C9302C;", close, exit0, "yes")
    d.edge(FLOW, now, pollw)
    d.edge(FLOW, pollw, pollg)
    d.edge(FLOW, pollg, adv)
    d.edge(FLOW, adv, steps)
    d.edge(FLOW + "fontColor=#1E7F3E;", steps, game, "yes")
    d.edge(FLOW, game, endstep)
    d.edge(FLOW + "exitX=0;exitY=0.5;entryX=0;entryY=0.5;", endstep, steps, "next step",
           points=[(250, 795), (250, 610)])
    d.edge(FLOW + "fontColor=#C9302C;", steps, prev, "no")
    d.edge(FLOW, prev, sleep)
    d.edge(FLOW + "exitX=1;exitY=0.5;entryX=0.5;entryY=0;", sleep, close, "next frame",
           points=[(900, 705), (900, 115), (cx, 115)])

    nx, nw = 930, 260
    n1 = d.vertex("<b>First version:</b> passed the time since startup, not the time since the last frame",
                  MISTAKE, nx, 470, nw, 70)
    n2 = d.vertex("<b>First version:</b> slept here once per due step, inside the step loop",
                  MISTAKE, nx, 670, nw, 70)
    n3 = d.vertex("<b>First version:</b> called end_step() once, after the whole batch",
                  MISTAKE, nx, 765, nw, 60)
    d.edge(LINK, n1, adv)
    d.edge(LINK, n2, sleep)
    d.edge(LINK, n3, endstep)

    d.vertex("Escape calls window.close(), which the next 'close requested?' sees. "
             "--exit-after-steps N returns 0 from inside the step loop after N steps.<br>"
             "Orange notes: what the first integrated loop did differently.",
             LEGEND, 40, 850, 1150, 46)
    d.write(path, "M1 main loop")


def dpi(path):
    d = Doc()
    d.vertex("Vespera: a 1280×720 client area at 150 % scaling (144 DPI)", TITLE, 40, 10, 1100, 40)

    s = 0.5                       # drawing scale: 1 physical pixel = 0.5 diagram units
    ox, oy = 80, 90               # outer window origin
    left, top, right, bottom = 11, 45, 11, 11
    cw, ch = 1280, 720
    ow, oh = cw + left + right, ch + top + bottom

    d.vertex("", "rounded=0;html=1;" + GRAY, ox, oy, ow * s, oh * s)
    d.vertex("Vespera", "text;html=1;fontSize=13;align=left;verticalAlign=middle;spacingLeft=8;" + FONT,
             ox, oy, ow * s, top * s)
    d.vertex("<b>client area</b><br>1280 × 720 physical pixels<br><small>what the M2 swapchain renders into</small>",
             "rounded=0;whiteSpace=wrap;html=1;fontSize=16;" + BLUE + FONT,
             ox + left * s, oy + top * s, cw * s, ch * s)

    dim = "endArrow=block;startArrow=block;endSize=6;startSize=6;endFill=1;startFill=1;fontSize=13;" + EDGE
    ax = ox + (ow * s) + 45
    d.edge(dim, value="776 px outer", sp=(ax, oy), tp=(ax, oy + oh * s))
    ay = oy + oh * s + 30
    d.edge(dim, value="1302 px outer", sp=(ox, ay), tp=(ox + ow * s, ay))

    callout = "shape=note;size=12;whiteSpace=wrap;html=1;fontSize=13;align=left;spacingLeft=8;" + NOTE + FONT
    nx = ox + ow * s + 150
    t1 = d.vertex("<b>title bar and top frame:</b> 45 px", callout, nx, oy - 5, 280, 40)
    t2 = d.vertex("<b>left, right and bottom frame:</b> 11 px each", callout, nx, oy + 200, 280, 50)
    leader = "endArrow=oval;endSize=5;endFill=1;dashed=1;strokeColor=#B8C0CC;html=1;"
    d.edge(leader, value="", sp=(nx, oy + 15), tp=(ox + ow * s - 40, oy + 10))
    d.edge(leader, value="", sp=(nx, oy + 225), tp=(ox + ow * s - 3, oy + 225))

    steps = [
        "<b>1.</b> SetProcessDpiAwarenessContext(<br>PER_MONITOR_AWARE_V2): Windows no longer stretches the window as a bitmap",
        "<b>2.</b> AdjustWindowRectExForDpi(1280×720, style, dpi): grows the rectangle by the frame for that DPI",
        "<b>3.</b> After CreateWindowExW: if GetDpiForWindow differs from the system DPI, redo step 2 and SetWindowPos",
    ]
    for i, text in enumerate(steps):
        d.vertex(text, "rounded=1;whiteSpace=wrap;html=1;fontSize=13;align=left;spacingLeft=8;" + GRAY + FONT,
                 nx, oy + 280 + i * 76, 470, 64)

    d.vertex("Frame sizes from AdjustWindowRectExForDpi on Windows 11 for this window's style "
             "(WS_OVERLAPPEDWINDOW without WS_THICKFRAME and WS_MAXIMIZEBOX). At 100 %: 8 px and 31 px.",
             LEGEND, 40, oy + 280 + 3 * 76 + 20, 1300, 40)
    d.write(path, "M1 DPI client area")


def x11_repeat(path):
    d = Doc()
    d.vertex("Vespera: holding W on X11", TITLE, 40, 10, 1120, 40)

    lane = "swimlane;horizontal=0;startSize=150;html=1;fontSize=14;fontStyle=1;whiteSpace=wrap;"
    d.vertex("what the X server sends", lane + "fillColor=#F7F8FA;strokeColor=#D5DAE1;", 40, 70, 1120, 150)
    d.vertex("what reaches ButtonState", lane + "fillColor=#F6F9FF;strokeColor=#9DB8F2;", 40, 240, 1120, 120)

    ev = "rounded=1;whiteSpace=wrap;html=1;fontSize=13;" + FONT
    kept = ev + BLUE
    dropped = ev + "fillColor=#F2F4F7;strokeColor=#B8C0CC;dashed=1;fontColor=#8A94A6;"
    events = [
        ("KeyPress W<br>t = 1000", kept, "press()"),
        ("KeyRelease W<br>t = 1660", dropped, None),
        ("KeyPress W<br>t = 1660", dropped, None),
        ("KeyRelease W<br>t = 1700", dropped, None),
        ("KeyPress W<br>t = 1700", dropped, None),
        ("KeyRelease W<br>t = 2150", kept, "release()"),
    ]
    x0, w, gap = 210, 140, 20
    for i, (label, style, call) in enumerate(events):
        x = x0 + i * (w + gap)
        e = d.vertex(label, style, x, 110, w, 56)
        if call:
            c = d.vertex(call, CODE, x, 280, w, 44)
            d.edge(FLOW, e, c)

    bracket = "shape=curlyBracket;rounded=1;labelPosition=center;verticalLabelPosition=bottom;align=center;verticalAlign=top;" \
              "direction=north;html=1;fontSize=13;strokeColor=#8A94A6;fontColor=#5A626E;"
    d.vertex("dropped: release + press with the same keycode and server time",
             bracket, x0 + 1 * (w + gap), 172, 4 * w + 3 * gap, 20)

    d.vertex("While W stays down, X auto-repeat sends release/press pairs. "
             "The xcb backend peeks at the next event and drops a KeyRelease that is followed by a KeyPress "
             "of the same key at the same time, so ButtonState sees one press and one release. "
             "Times are illustrative, in server milliseconds.",
             LEGEND, 40, 380, 1120, 60)
    d.write(path, "M1 X11 auto-repeat")


if __name__ == "__main__":
    out = sys.argv[1]
    structure(out + "/m1-structure.drawio")
    latches(out + "/m1-button-latches.drawio")
    main_loop(out + "/m1-main-loop.drawio")
    dpi(out + "/m1-dpi-client-area.drawio")
    x11_repeat(out + "/m1-x11-repeat.drawio")
