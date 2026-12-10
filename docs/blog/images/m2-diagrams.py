"""The M2 blog diagrams, written as both .drawio files and crisp 2x .png images.

The palette and conventions match m0-dependencies.drawio and m1-diagrams.py:
- m2-frame.drawio / m2-frame.png: one frame's data flow, including routines.tick(), the overlay, and the buffer_count() - 1 wait
- m2-hot-reload.drawio / m2-hot-reload.png: staged SGL hot reload (watcher thread -> stage generation inside acquire() -> content-keyed pipeline cache -> error logged once)

Regenerate from this directory with:
    uv run --with pillow python m2-diagrams.py .
If draw.io desktop is installed, the .drawio files can also be exported with:
    draw.io -x -f png -s 2 -b 16 -o <name>.png <name>.drawio
"""
import math
import sys
from xml.sax.saxutils import escape, quoteattr
from PIL import Image, ImageDraw, ImageFont

FONT = "fontColor=#1B1F24;"
BLUE = "fillColor=#EEF4FF;strokeColor=#9DB8F2;"
GRAY = "fillColor=#F2F4F7;strokeColor=#B8C0CC;"
GREEN = "fillColor=#E7F6EC;strokeColor=#8BCB9F;"
YELLOW = "fillColor=#FFF6E0;strokeColor=#E8C36A;"
NOTE = "fillColor=#FFF9DB;strokeColor=#E9D58A;"
ORANGE = "fillColor=#FFF0E5;strokeColor=#F0B48A;"
EDGE = "strokeColor=#8A94A6;fontColor=#5A626E;html=1;labelBackgroundColor=default;defaultLabelBackgroundColor=page;"

TITLE = "text;html=1;fontSize=20;fontStyle=1;align=center;verticalAlign=middle;"
LEGEND = "text;html=1;fontSize=13;align=left;verticalAlign=middle;whiteSpace=wrap;fontColor=#5A626E;"
GROUP = "swimlane;startSize=26;html=1;fontSize=14;fontStyle=1;"
STEP = "rounded=1;whiteSpace=wrap;html=1;fontSize=14;" + BLUE + FONT
CODE = "rounded=1;whiteSpace=wrap;html=1;fontSize=14;fontFamily=Courier New;" + BLUE + FONT
DECISION = "rhombus;whiteSpace=wrap;html=1;fontSize=14;" + YELLOW + FONT
TERMINAL = "rounded=1;arcSize=50;whiteSpace=wrap;html=1;fontSize=14;" + GREEN + FONT
CALLOUT = "shape=note;size=12;whiteSpace=wrap;html=1;fontSize=13;align=left;spacingLeft=8;" + NOTE + FONT
WARN = "shape=note;size=12;whiteSpace=wrap;html=1;fontSize=13;align=left;spacingLeft=8;" + ORANGE + FONT
FLOW = "edgeStyle=orthogonalEdgeStyle;rounded=1;endArrow=block;endFill=1;endSize=8;fontSize=13;" + EDGE
DASH = "edgeStyle=orthogonalEdgeStyle;rounded=1;dashed=1;endArrow=open;endSize=8;fontSize=13;" + EDGE
LINK = "endArrow=none;dashed=1;strokeColor=#E0B870;html=1;"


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


# ---------------------------------------------------------------- 2x PIL renderer matching draw.io export (-s 2 -b 16)

SCALE = 2


def load_font(family, size, bold=False, italic=False):
    px = int(round(size * SCALE))
    candidates = []
    if family == "mono":
        candidates = ["C:/Windows/Fonts/courbd.ttf" if bold else "C:/Windows/Fonts/cour.ttf",
                      "C:/Windows/Fonts/consolab.ttf" if bold else "C:/Windows/Fonts/consola.ttf"]
    else:
        if bold:
            candidates = ["C:/Windows/Fonts/arialbd.ttf", "C:/Windows/Fonts/segoeuib.ttf"]
        elif italic:
            candidates = ["C:/Windows/Fonts/ariali.ttf", "C:/Windows/Fonts/segoeuii.ttf"]
        else:
            candidates = ["C:/Windows/Fonts/arial.ttf", "C:/Windows/Fonts/segoeui.ttf"]
    for p in candidates:
        try:
            return ImageFont.truetype(p, px)
        except OSError:
            continue
    return ImageFont.load_default()


class Canvas:
    def __init__(self, w, h):
        self.w = w
        self.h = h
        self.img = Image.new("RGBA", (w * SCALE, h * SCALE), (255, 255, 255, 255))
        self.draw = ImageDraw.Draw(self.img)

    def s(self, v):
        return int(round(v * SCALE))

    def group_box(self, title, x, y, w, h, fill, stroke, header_fill=None):
        x0, y0, x1, y1 = self.s(x), self.s(y), self.s(x + w), self.s(y + h)
        hh = self.s(26)
        self.draw.rectangle([x0, y0, x1, y1], fill=fill, outline=stroke, width=SCALE)
        self.draw.rectangle([x0, y0, x1, y0 + hh], fill=header_fill or fill, outline=stroke, width=SCALE)
        font = load_font("sans", 14, bold=True)
        self.draw.text(((x0 + x1) / 2, y0 + hh / 2), title, fill="#1B1F24", font=font, anchor="mm")

    def rounded_box(self, lines, x, y, w, h, fill="#EEF4FF", stroke="#9DB8F2", radius=8, align="center"):
        x0, y0, x1, y1 = self.s(x), self.s(y), self.s(x + w), self.s(y + h)
        self.draw.rounded_rectangle([x0, y0, x1, y1], radius=self.s(radius), fill=fill, outline=stroke, width=SCALE)
        self._draw_lines(lines, x, y, w, h, align=align)

    def note_box(self, lines, x, y, w, h, fill="#FFF9DB", stroke="#E9D58A"):
        x0, y0, x1, y1 = self.s(x), self.s(y), self.s(x + w), self.s(y + h)
        fold = self.s(12)
        poly = [(x0, y0), (x1 - fold, y0), (x1, y0 + fold), (x1, y1), (x0, y1)]
        self.draw.polygon(poly, fill=fill, outline=stroke, width=SCALE)
        self.draw.polygon([(x1 - fold, y0), (x1 - fold, y0 + fold), (x1, y0 + fold)], fill=fill, outline=stroke, width=SCALE)
        self._draw_lines(lines, x + 8, y, w - 16, h, align="left")

    def diamond(self, lines, x, y, w, h, fill="#FFF6E0", stroke="#E8C36A"):
        x0, y0, x1, y1 = self.s(x), self.s(y), self.s(x + w), self.s(y + h)
        cx, cy = (x0 + x1) // 2, (y0 + y1) // 2
        poly = [(cx, y0), (x1, cy), (cx, y1), (x0, cy)]
        self.draw.polygon(poly, fill=fill, outline=stroke, width=SCALE)
        self._draw_lines(lines, x, y, w, h, align="center")

    def _draw_lines(self, lines, x, y, w, h, align="center"):
        # lines is a list of tuples: (text, family, size, bold, color)
        rendered = []
        total_h = 0
        gap = self.s(4)
        for item in lines:
            text, fam, sz, bold, col = item
            font = load_font(fam, sz, bold=bold)
            bbox = self.draw.textbbox((0, 0), text, font=font)
            lh = bbox[3] - bbox[1]
            rendered.append((text, font, col, lh))
            total_h += lh
        if len(rendered) > 1:
            total_h += gap * (len(rendered) - 1)
        cy = self.s(y + h / 2) - total_h / 2
        for text, font, col, lh in rendered:
            if align == "center":
                tx = self.s(x + w / 2)
                self.draw.text((tx, cy + lh / 2), text, fill=col, font=font, anchor="mm")
            else:
                tx = self.s(x)
                self.draw.text((tx, cy + lh / 2), text, fill=col, font=font, anchor="lm")
            cy += lh + gap

    def title(self, text, x, y, w, h):
        font = load_font("sans", 20, bold=True)
        self.draw.text((self.s(x + w / 2), self.s(y + h / 2)), text, fill="#1B1F24", font=font, anchor="mm")

    def legend(self, lines, x, y):
        font = load_font("sans", 13, bold=False)
        cy = self.s(y)
        for line in lines:
            self.draw.text((self.s(x), cy), line, fill="#5A626E", font=font, anchor="la")
            cy += self.s(19)

    def polyline(self, pts, color="#8A94A6", dashed=False, arrow=True, open_arrow=False, label=None, label_pos=None, label_color="#5A626E"):
        spts = [(self.s(px), self.s(py)) for px, py in pts]
        for i in range(len(spts) - 1):
            p0, p1 = spts[i], spts[i + 1]
            if dashed:
                self._dashed_seg(p0, p1, color)
            else:
                self.draw.line([p0, p1], fill=color, width=SCALE)
        if arrow and len(spts) >= 2:
            self._arrow_head(spts[-2], spts[-1], color, filled=not open_arrow)
        if label:
            lx, ly = label_pos if label_pos else ((pts[0][0] + pts[-1][0]) / 2, (pts[0][1] + pts[-1][1]) / 2)
            font = load_font("sans", 12.5, bold=False)
            slx, sly = self.s(lx), self.s(ly)
            bbox = self.draw.textbbox((slx, sly), label, font=font, anchor="mm")
            pad = self.s(3)
            self.draw.rectangle([bbox[0] - pad, bbox[1] - pad, bbox[2] + pad, bbox[3] + pad], fill=(255, 255, 255, 255))
            self.draw.text((slx, sly), label, fill=label_color, font=font, anchor="mm")

    def _dashed_seg(self, p0, p1, color):
        dx, dy = p1[0] - p0[0], p1[1] - p0[1]
        dist = math.hypot(dx, dy)
        if dist == 0:
            return
        ux, uy = dx / dist, dy / dist
        dash = self.s(6)
        gap = self.s(4)
        t = 0.0
        while t < dist:
            t1 = min(dist, t + dash)
            self.draw.line([(p0[0] + ux * t, p0[1] + uy * t), (p0[0] + ux * t1, p0[1] + uy * t1)], fill=color, width=SCALE)
            t += dash + gap

    def _arrow_head(self, p0, p1, color, filled=True):
        dx, dy = p1[0] - p0[0], p1[1] - p0[1]
        dist = math.hypot(dx, dy)
        if dist == 0:
            return
        ux, uy = dx / dist, dy / dist
        px, py = -uy, ux
        size = self.s(9)
        wing = self.s(4.5)
        b0 = (p1[0] - ux * size + px * wing, p1[1] - uy * size + py * wing)
        b1 = (p1[0] - ux * size - px * wing, p1[1] - uy * size - py * wing)
        if filled:
            self.draw.polygon([p1, b0, b1], fill=color)
        else:
            self.draw.line([b0, p1, b1], fill=color, width=SCALE)

    def save(self, path):
        self.img.save(path, format="PNG")


# ---------------------------------------------------------------- Diagram 1: m2-frame (one frame's data flow)

def build_m2_frame(drawio_path, png_path):
    d = Doc()
    d.vertex("Vespera: one frame in M2, from OS poll to vsync wait", TITLE, 30, 10, 1180, 38)

    # Groups
    g_poll = d.vertex("1. OS poll & fixed simulation steps", GROUP + "fillColor=#F7F8FA;strokeColor=#D5DAE1;", 30, 60, 560, 260)
    g_ui = d.vertex("2. ImGui frame (src/ui/ + main.cpp)", GROUP + "fillColor=#F3FAF5;strokeColor=#8BCB9F;", 630, 60, 580, 260)
    g_render = d.vertex("3. Renderer::render_frame (src/render/)", GROUP + "fillColor=#F6F9FF;strokeColor=#9DB8F2;", 30, 355, 1180, 415)

    # Draw.io nodes inside groups
    pw = d.vertex("<b>window.poll_events(input)</b><br><small>keys &amp; mouse → InputState<br>WM_CHAR / keysyms + wheel → FrameInput</small>",
                  STEP, 25, 42, 250, 74, g_poll)
    pg = d.vertex("<b>gamepad.poll(input.m_Gamepad, now)</b><br><small>sticks, triggers, buttons</small>",
                  STEP, 295, 42, 240, 74, g_poll)
    st = d.vertex("<b>for each due step (FixedStep::advance)</b><br><font face='Courier New'>game_step(input)</font> — Escape ignored while <font face='Courier New'>imgui.wants_keyboard()</font><br><font face='Courier New'>input.end_step()</font> — clears step latches &amp; mouse deltas",
                  STEP, 25, 152, 510, 84, g_poll)
    d.edge(FLOW, pw, st, "InputState", g_poll)
    d.edge(FLOW, pg, st, "", g_poll)

    uf = d.vertex("<b>imgui.new_frame(input, frame_input, size, dt)</b><br><small>diffs down flags against last sent state → AddKeyEvent / AddMouseButtonEvent<br> drains FrameInput.m_Text &amp; m_Wheel → ImGui::NewFrame()</small>",
                  STEP, 25, 42, 530, 82, g_ui)
    ub = d.vertex("<b>build overlay &amp; ImGui::Render()</b><br><small>frame ms, steps this frame, InputText, scrolling list → ImDrawData*</small>",
                  STEP, 25, 158, 530, 78, g_ui)
    d.edge(FLOW, uf, ub, "", g_ui)
    d.edge(DASH, pw, uf, "FrameInput + down state")

    # Render group nodes
    rtick = d.vertex("<font face='Courier New'>ctx-&gt;routines.tick()</font><br><small>starts &amp; refreshes render routines</small>",
                     STEP, 25, 48, 250, 62, g_render)
    csize = d.vertex("client_size<br>&gt; 0 × 0 ?", DECISION, 315, 39, 150, 80, g_render)
    sleep10 = d.vertex("return false →<br><font face='Courier New'>sleep(10 ms)</font>", TERMINAL, 310, 155, 160, 52, g_render)
    tref = d.vertex("<b>TrianglePass::refresh(*ctx)</b><br><small>acquires main_vs &amp; main_ps; rebuilds pipeline if generation sum moved</small>",
                    STEP, 510, 48, 340, 62, g_render)
    acq = d.vertex("<font face='Courier New'>acquire_backbuffer()</font><br><font face='Courier New'>create_command_list()</font>",
                   CODE, 890, 48, 265, 62, g_render)

    trec = d.vertex("<b>Pass 1: TrianglePass::record</b><br><small><font face='Courier New'>target.cleared(0.1, 0.2, 0.3, 1.0)</font><br>draws 3 vertices from <font face='Courier New'>@vertex_index</font></small>",
                    STEP, 890, 150, 265, 76, g_render)
    iprep = d.vertex("<b>sr::imgui_routine::prepare(*cmd, overlay)</b><br><small>uploads font/UI textures &amp; geometry before the pass</small>",
                     STEP, 510, 150, 340, 76, g_render)
    iexec = d.vertex("<b>Pass 2: sr::imgui_routine::execute(pass, frame)</b><br><small><font face='Courier New'>target.preserved()</font> keeps the triangle underneath</small>",
                     STEP, 510, 258, 340, 68, g_render)
    sub = d.vertex("<font face='Courier New'>submit_command_list_and_present()</font><br><font face='Courier New'>ctx-&gt;advance_epoch()</font>",
                   CODE, 890, 258, 265, 68, g_render)
    wait = d.vertex("<b>Wait for epochs in flight ≤ buffer_count() − 1</b><br><small><font face='Courier New'>cc::async_blocking_get(ctx-&gt;epochs_in_flight_completion(n - 1))</font> — paces the loop with vsync</small>",
                    TERMINAL, 510, 348, 645, 52, g_render)

    n_tick = d.vertex("<b>Silent trap:</b> must run before testing 0×0, and every frame — without it ImGui's shaders never finish initializing and the overlay never draws.",
                      CALLOUT, 25, 240, 445, 72, g_render)
    n_sem = d.vertex("<b>Why buffer_count() − 1:</b> waiting with buffer_count() reuses a swapchain acquire semaphore while its previous wait is still pending (VUID-01779).",
                     WARN, 25, 330, 445, 70, g_render)

    d.edge(FLOW, ub, rtick, "ImDrawData*")
    d.edge(FLOW, rtick, csize, "", g_render)
    d.edge(FLOW + "fontColor=#C9302C;", csize, sleep10, "no (minimised)", g_render)
    d.edge(FLOW + "fontColor=#1E7F3E;", csize, tref, "yes", g_render)
    d.edge(FLOW, tref, acq, "", g_render)
    d.edge(FLOW, acq, trec, "", g_render)
    d.edge(FLOW, trec, iprep, "", g_render)
    d.edge(FLOW, iprep, iexec, "", g_render)
    d.edge(FLOW, iexec, sub, "", g_render)
    d.edge(FLOW, sub, wait, "", g_render)
    d.edge(LINK, n_tick, rtick, "", g_render)
    d.edge(LINK, n_sem, wait, "", g_render)

    d.vertex("Solid arrow: control and command-list order inside one frame. Dashed arrow: per-frame input state read by ImGuiPlatform. "
             "Waiting on epochs_in_flight_completion with vsync replaces M1's sleep and scoped_scheduler_tick.",
             LEGEND, 30, 782, 1180, 40)
    d.write(drawio_path, "M2 frame data flow")

    # Render 2x PNG
    c = Canvas(1240, 835)
    c.title("Vespera: one frame in M2, from OS poll to vsync wait", 30, 10, 1180, 38)

    c.group_box("1. OS poll & fixed simulation steps", 30, 60, 560, 260, "#F7F8FA", "#D5DAE1", "#EEF1F6")
    c.group_box("2. ImGui frame (src/ui/ + main.cpp)", 630, 60, 580, 260, "#F3FAF5", "#8BCB9F", "#E3F3E8")
    c.group_box("3. Renderer::render_frame (src/render/)", 30, 355, 1180, 415, "#F6F9FF", "#9DB8F2", "#E6F0FF")

    # Group 1 boxes (absolute coords)
    c.rounded_box([
        ("window.poll_events(input)", "mono", 13, True, "#1B1F24"),
        ("keys & mouse → InputState", "sans", 12, False, "#5A626E"),
        ("text + wheel → FrameInput", "sans", 12, False, "#5A626E"),
    ], 55, 102, 250, 74)
    c.rounded_box([
        ("gamepad.poll(gamepad, now)", "mono", 13, True, "#1B1F24"),
        ("sticks, triggers, buttons", "sans", 12, False, "#5A626E"),
    ], 325, 102, 240, 74)
    c.rounded_box([
        ("for each due step (FixedStep::advance)", "sans", 13.5, True, "#1B1F24"),
        ("game_step(input) — Escape ignored while imgui.wants_keyboard()", "mono", 11.5, False, "#1B1F24"),
        ("input.end_step() — clears step latches & mouse deltas", "mono", 11.5, False, "#5A626E"),
    ], 55, 212, 510, 84)
    c.polyline([(180, 176), (180, 212)], label="InputState", label_pos=(222, 194))
    c.polyline([(445, 176), (445, 212)])

    # Group 2 boxes
    c.rounded_box([
        ("imgui.new_frame(input, frame_input, size, dt)", "mono", 13, True, "#1B1F24"),
        ("diffs down flags against last sent state → AddKeyEvent / AddMouseButtonEvent", "sans", 12, False, "#5A626E"),
        ("drains FrameInput.m_Text & m_Wheel → ImGui::NewFrame()", "sans", 12, False, "#5A626E"),
    ], 655, 102, 530, 82)
    c.rounded_box([
        ("build overlay & ImGui::Render()", "sans", 14, True, "#1B1F24"),
        ("frame ms, steps this frame, InputText, scrolling list → ImDrawData*", "sans", 12, False, "#5A626E"),
    ], 655, 218, 530, 78)
    c.polyline([(920, 184), (920, 218)])
    c.polyline([(295, 176), (295, 194), (610, 194), (610, 143), (655, 143)], dashed=True, open_arrow=True,
               label="FrameInput + down flags", label_pos=(500, 194))

    # Group 3 boxes
    c.rounded_box([
        ("ctx->routines.tick()", "mono", 13.5, True, "#1B1F24"),
        ("starts & refreshes routines", "sans", 12, False, "#5A626E"),
    ], 55, 403, 250, 62)
    c.diamond([
        ("client_size", "sans", 13, True, "#1B1F24"),
        ("> 0 × 0 ?", "sans", 13, True, "#1B1F24"),
    ], 345, 394, 150, 80)
    c.rounded_box([
        ("return false →", "sans", 12.5, False, "#1B1F24"),
        ("sleep(10 ms)", "mono", 13, True, "#1B1F24"),
    ], 340, 510, 160, 52, fill="#E7F6EC", stroke="#8BCB9F", radius=24)
    c.rounded_box([
        ("TrianglePass::refresh(*ctx)", "mono", 13.5, True, "#1B1F24"),
        ("acquires main_vs & main_ps; rebuilds if generation moved", "sans", 11.5, False, "#5A626E"),
    ], 540, 403, 340, 62)
    c.rounded_box([
        ("acquire_backbuffer()", "mono", 13, True, "#1B1F24"),
        ("create_command_list()", "mono", 13, True, "#1B1F24"),
    ], 920, 403, 265, 62)

    c.rounded_box([
        ("Pass 1: TrianglePass::record", "sans", 13.5, True, "#1B1F24"),
        ("target.cleared(0.1, 0.2, 0.3, 1.0)", "mono", 11.5, False, "#5A626E"),
        ("3 vertices from @vertex_index", "sans", 12, False, "#5A626E"),
    ], 920, 505, 265, 76)
    c.rounded_box([
        ("sr::imgui_routine::prepare(*cmd, overlay)", "mono", 12.5, True, "#1B1F24"),
        ("uploads font/UI textures & geometry", "sans", 12, False, "#5A626E"),
        ("before the overlay render pass", "sans", 12, False, "#5A626E"),
    ], 540, 505, 340, 76)
    c.rounded_box([
        ("Pass 2: sr::imgui_routine::execute(pass, frame)", "mono", 12, True, "#1B1F24"),
        ("target.preserved() keeps the triangle underneath", "sans", 12, False, "#5A626E"),
    ], 540, 613, 340, 68)
    c.rounded_box([
        ("submit_command_list_and_present()", "mono", 12, True, "#1B1F24"),
        ("ctx->advance_epoch()", "mono", 12.5, True, "#1B1F24"),
    ], 920, 613, 265, 68)
    c.rounded_box([
        ("Wait for epochs in flight ≤ buffer_count() − 1  (paces the loop with vsync)", "sans", 13.5, True, "#1B1F24"),
        ("cc::async_blocking_get(ctx->epochs_in_flight_completion(swapchain->buffer_count() - 1))", "mono", 12, False, "#1B1F24"),
    ], 540, 703, 645, 52, fill="#E7F6EC", stroke="#8BCB9F", radius=24)

    c.note_box([
        ("Silent trap: must run before testing 0×0,", "sans", 12.5, True, "#1B1F24"),
        ("and every frame — without it ImGui's shaders", "sans", 12, False, "#1B1F24"),
        ("never initialize and the overlay never draws.", "sans", 12, False, "#1B1F24"),
    ], 55, 595, 445, 72, fill="#FFF9DB", stroke="#E9D58A")
    c.note_box([
        ("Why buffer_count() − 1: waiting with buffer_count()", "sans", 12.5, True, "#1B1F24"),
        ("reuses a swapchain acquire semaphore while its", "sans", 12, False, "#1B1F24"),
        ("previous wait is still pending (VUID-01779).", "sans", 12, False, "#1B1F24"),
    ], 55, 685, 445, 70, fill="#FFF0E5", stroke="#F0B48A")

    # Flow lines into and inside Group 3
    c.polyline([(920, 296), (920, 336), (180, 336), (180, 403)], label="ImDrawData*", label_pos=(550, 336))
    c.polyline([(305, 434), (345, 434)])
    c.polyline([(420, 474), (420, 510)], label="no (0×0)", label_pos=(456, 492), label_color="#C9302C")
    c.polyline([(495, 434), (540, 434)], label="yes", label_pos=(517, 420), label_color="#1E7F3E")
    c.polyline([(880, 434), (920, 434)])
    c.polyline([(1052, 465), (1052, 505)])
    c.polyline([(920, 543), (880, 543)])
    c.polyline([(710, 581), (710, 613)])
    c.polyline([(880, 647), (920, 647)])
    c.polyline([(1052, 681), (1052, 703)])

    # Dotted links from callout notes
    c.polyline([(180, 595), (180, 465)], color="#E0B870", dashed=True, arrow=False)
    c.polyline([(500, 729), (540, 729)], color="#F0B48A", dashed=True, arrow=False)

    c.legend([
        "Solid arrow: control and command-list order inside one frame. Dashed arrow: per-frame input state read by ImGuiPlatform.",
        "Waiting on epochs_in_flight_completion with vsync replaces M1's sleep and scoped_scheduler_tick.",
    ], 30, 784)
    c.save(png_path)


# ---------------------------------------------------------------- Diagram 2: m2-hot-reload (staged SGL hot reload)

def build_m2_hot_reload(drawio_path, png_path):
    d = Doc()
    d.vertex("Vespera: staged SGL hot reload across threads", TITLE, 30, 10, 1180, 38)

    lane1 = d.vertex("Build time &amp; file-watcher thread (slib::shader_library)", GROUP + "fillColor=#F7F8FA;strokeColor=#D5DAE1;", 30, 60, 1180, 175)
    lane2 = d.vertex("Render thread: TrianglePass::refresh(*ctx) each frame", GROUP + "fillColor=#F6F9FF;strokeColor=#9DB8F2;", 30, 260, 1180, 240)

    b1 = d.vertex("<b>triangle.sgl</b><br><small>edited &amp; saved on disk</small>", STEP, 25, 48, 220, 68, lane1)
    b2 = d.vertex("<b>slib watcher thread</b><br><small>Windows: OS file notification<br>Linux: 200 ms poll</small>", STEP, 295, 48, 260, 68, lane1)
    b3 = d.vertex("<b>SGL → SPIR-V compile</b><br><small>native SGL SPIR-V writer (no DXC)<br>cached in SQLite blob-cache</small>", STEP, 605, 48, 285, 68, lane1)
    b4 = d.vertex("<b>Staged on asset</b><br><small>new bytecode ready, or <font face='Courier New'>last_error()</font> set;<br><font face='Courier New'>generation()</font> has <b>not</b> moved yet</small>",
                   CALLOUT, 935, 42, 220, 80, lane1)
    d.edge(FLOW, b1, b2, "save", lane1)
    d.edge(FLOW, b2, b3, "", lane1)
    d.edge(FLOW, b3, b4, "", lane1)

    r1 = d.vertex("<b>1. Acquire both stages</b><br><font face='Courier New'>main_vs-&gt;acquire(ctx)<br>main_ps-&gt;acquire(ctx)</font><br><small>applies a staged reload &amp; bumps generation()</small>",
                  STEP, 25, 55, 280, 92, lane2)
    r2 = d.vertex("generation sum<br>!= m_BuildGeneration ?", DECISION, 350, 51, 200, 100, lane2)
    r3 = d.vertex("<b>2a. Re-acquire raster pipeline</b><br><font face='Courier New'>ctx.cached.acquire_raster_pipeline(...)</font><br><small>content-keyed cache returns the new pipeline;<br>old handle replaced while epochs finish</small>",
                  TERMINAL, 595, 36, 330, 80, lane2)
    r4 = d.vertex("<b>2b. Keep current pipeline</b><br><small>lookup only; no rebuild</small>",
                  STEP, 595, 140, 330, 64, lane2)
    r5 = d.vertex("<b>3. Every frame, either way:</b><br>check <font face='Courier New'>last_error()</font> on both stages; log a new error <b>once</b>, keep the last good pipeline",
                  WARN, 970, 60, 185, 130, lane2)

    d.edge(DASH, b4, r1, "staged state promoted inside acquire()")
    d.edge(FLOW, r1, r2, "", lane2)
    d.edge(FLOW + "fontColor=#1E7F3E;", r2, r3, "yes", lane2)
    d.edge(FLOW, r2, r4, "no", lane2)
    d.edge(FLOW, r3, r5, "", lane2)
    d.edge(FLOW, r4, r5, "", lane2)

    d.vertex("Why acquire() runs every frame: a stage's generation() only advances inside acquire(). "
             "TrianglePass::create also reads the generation before acquiring the pipeline so an edit landing mid-build is caught on the next frame.",
             LEGEND, 30, 515, 1180, 40)
    d.write(drawio_path, "M2 shader hot reload")

    # Render 2x PNG
    c = Canvas(1240, 575)
    c.title("Vespera: staged SGL hot reload across threads", 30, 10, 1180, 38)

    c.group_box("1. File watcher thread (slib::shader_library::start_hot_reload)", 30, 60, 1180, 175, "#F7F8FA", "#D5DAE1", "#EEF1F6")
    c.group_box("2. Render thread: TrianglePass::refresh(*ctx) each frame", 30, 260, 1180, 240, "#F6F9FF", "#9DB8F2", "#E6F0FF")

    c.rounded_box([
        ("triangle.sgl", "mono", 14, True, "#1B1F24"),
        ("edited & saved on disk", "sans", 12, False, "#5A626E"),
    ], 55, 112, 210, 74)
    c.rounded_box([
        ("slib watcher thread", "sans", 13.5, True, "#1B1F24"),
        ("Windows: OS file notification", "sans", 12, False, "#5A626E"),
        ("Linux: 200 ms poll", "sans", 12, False, "#5A626E"),
    ], 310, 112, 250, 74)
    c.rounded_box([
        ("SGL → SPIR-V compile", "sans", 13.5, True, "#1B1F24"),
        ("native SGL SPIR-V writer (no DXC)", "sans", 12, False, "#5A626E"),
        ("cached in SQLite blob-cache", "sans", 12, False, "#5A626E"),
    ], 605, 112, 280, 74)
    c.note_box([
        ("Staged on the shader asset:", "sans", 12.5, True, "#1B1F24"),
        ("new SPIR-V ready, or last_error() set;", "sans", 12, False, "#1B1F24"),
        ("generation() has NOT moved yet.", "sans", 12, True, "#1B1F24"),
    ], 930, 106, 255, 86, fill="#FFF9DB", stroke="#E9D58A")

    c.polyline([(265, 149), (310, 149)], label="save", label_pos=(287, 134))
    c.polyline([(560, 149), (605, 149)])
    c.polyline([(885, 149), (930, 149)])

    # Lane 2 boxes
    c.rounded_box([
        ("1. Acquire both stages", "sans", 13.5, True, "#1B1F24"),
        ("main_vs->acquire(ctx)", "mono", 11.5, False, "#1B1F24"),
        ("main_ps->acquire(ctx)", "mono", 11.5, False, "#1B1F24"),
        ("applies a staged reload & bumps generation()", "sans", 12, False, "#5A626E"),
    ], 55, 315, 280, 92)
    c.diamond([
        ("generation sum !=", "sans", 12.5, True, "#1B1F24"),
        ("m_BuildGeneration ?", "mono", 12, True, "#1B1F24"),
    ], 380, 311, 200, 100)
    c.rounded_box([
        ("2a. Re-acquire raster pipeline", "sans", 13.5, True, "#1B1F24"),
        ("ctx.cached.acquire_raster_pipeline(...)", "mono", 11.5, False, "#1B1F24"),
        ("content-keyed cache returns the new pipeline;", "sans", 12, False, "#5A626E"),
        ("old handle replaced while epochs finish", "sans", 12, False, "#5A626E"),
    ], 625, 296, 330, 84, fill="#E7F6EC", stroke="#8BCB9F", radius=16)
    c.rounded_box([
        ("2b. Keep current pipeline", "sans", 13.5, True, "#1B1F24"),
        ("lookup only; no rebuild", "sans", 12, False, "#5A626E"),
    ], 625, 400, 330, 64)
    c.note_box([
        ("3. Every frame, either way:", "sans", 12.5, True, "#1B1F24"),
        ("check last_error() on", "sans", 12, False, "#1B1F24"),
        ("both stages; log a new", "sans", 12, False, "#1B1F24"),
        ("error once, keep the", "sans", 12, False, "#1B1F24"),
        ("last good pipeline", "sans", 12, False, "#1B1F24"),
    ], 1000, 318, 185, 130, fill="#FFF0E5", stroke="#F0B48A")

    c.polyline([(1057, 192), (1057, 245), (195, 245), (195, 315)], dashed=True, open_arrow=True,
               label="staged state promoted inside acquire()", label_pos=(626, 245))
    c.polyline([(335, 361), (380, 361)])
    c.polyline([(580, 361), (600, 361), (600, 338), (625, 338)], label="yes", label_pos=(600, 342), label_color="#1E7F3E")
    c.polyline([(600, 361), (600, 432), (625, 432)], label="no", label_pos=(600, 398))
    c.polyline([(955, 338), (977, 338), (977, 383), (1000, 383)])
    c.polyline([(955, 432), (977, 432), (977, 383)], arrow=False)

    c.legend([
        "Why acquire() runs every frame: a stage's generation() only advances inside acquire().",
        "TrianglePass::create also reads the generation before acquiring the pipeline so an edit landing mid-build is caught on the next frame.",
    ], 30, 518)
    c.save(png_path)


if __name__ == "__main__":
    out = sys.argv[1]
    build_m2_frame(out + "/m2-frame.drawio", out + "/m2-frame.png")
    build_m2_hot_reload(out + "/m2-hot-reload.drawio", out + "/m2-hot-reload.png")
