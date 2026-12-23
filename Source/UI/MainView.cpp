#include "MainView.h"
#include <complex>
#include "Shell.h"
#include "Panels.h"
#include "SynthPanel.h"
#include "Sheets.h"
#include "LearnOverlay.h"
#include "SpatialPanel.h"
#include "InstrumentPanels.h"
#include "StudioView.h"
#include "Sessions.h"
#include "../App/FxPresets.h"
#include "../Engine/StripMix.h"

namespace arco {

static const char* STATE_NAMES[11] = { "EMPTY", "WAITING", "RECORDING", "PLAYING", "ARMED", "OVERDUB", "COUNT-IN", "RECORDING", "STOPPED", "STARTING", "STOPPING" };
static juce::Colour stateColour(int s) {
    switch (s) {
        case 1: case 4: case 6: case 9: return Theme::amber();
        case 2: case 7: return Theme::red();
        case 3: return Theme::green();
        case 5: return Theme::c(Theme::rgb(0.80f, 0.38f, 0.80f));
        case 8: return Theme::c(Theme::rgb(0.24f, 0.34f, 0.50f));
        case 10: return Theme::c(Theme::rgb(0.55f, 0.62f, 0.30f));
        default: return Theme::btn();
    }
}
static const std::vector<std::string> DOTS = { "eq", "drv", "trm", "phs", "swl", "cho", "dly", "rev", "fxb", "shd", "halo", "res", "grn", "frz", "spc", "orb" };
static void label(juce::Graphics& g, const juce::String& t, juce::Rectangle<int> r, float fs, juce::Colour c, int w = 0,
                  juce::Justification j = juce::Justification::centredLeft) {
    g.setColour(Theme::ink(c)); g.setFont(Theme::font(fs, w)); g.drawFittedText(t, r, j, 1, 0.8f);
}

// 2.1: effect names as words (Space, Drive, EQ, FX box) in the soft design
static juce::String niceName(const juce::String& n) {
    if (!Theme::softUI()) return n;
    auto w = juce::StringArray::fromTokens(n, " ", ""); juce::String out;
    for (int i = 0; i < w.size(); ++i) { auto t = w[i]; if (t.length() > 2 && !(i == 0 && t.length() == 3 && t == "EQ")) t = i == 0 ? t.substring(0, 1) + t.substring(1).toLowerCase() : t.toLowerCase();
        if (i == 0 && t.length() <= 3 && t.toUpperCase() == t) {} out << (i ? " " : "") << t; }
    return out;
}
// 2.1: the small labels (PAN, VOL, IN 1 ...): monospace in the soft design
static void mlabel(juce::Graphics& g, const juce::String& t, juce::Rectangle<int> r, float fs, juce::Colour c, juce::Justification j = juce::Justification::centredLeft) {
    g.setColour(Theme::ink(c)); g.setFont(Theme::softUI() ? Theme::mono(fs) : Theme::font(fs, 2)); g.drawFittedText(Theme::softUI() ? t.toUpperCase() : t, r, j, 1, 0.8f);
}
// ===================================================================== one strip
// 1.6: the new design - the state inside the screen, big REC / PLAY, segmented rows, a long fader with a dB scale.
// Every control as before (the same IDs: MIDI learn, the phone remote).
static Pill* segPill(juce::OwnedArray<juce::Component>& kids, juce::Component* parent, const juce::String& t, ColourFn col, int seg, float fs = 9.0f) {
    auto* p = new Pill(t, std::move(col), fs, 9.0f); p->seg = seg; p->tint = true; kids.add(p); parent->addAndMakeVisible(p); return p;
}
// 2.1: a text button with no box (Clear · 1× · File)
static Pill* textPill(juce::OwnedArray<juce::Component>& kids, juce::Component* parent, const juce::String& t, float fs = 10.5f) {
    auto* p = new Pill(t, [] { return juce::Colours::transparentBlack; }, fs, 9.0f); p->weight = 1; kids.add(p); parent->addAndMakeVisible(p); return p;
}

// ===================================================================== 2.1: the loop dial
// ticks round the loop, lit up to where it is now; bar.beat inside. A live strip: the input level instead.
class LoopDial : public juce::Component, public juce::FileDragAndDropTarget {
public:
    std::function<float()> progress;               // 0..1, < 0: nothing playing
    ColourFn colour;
    std::function<juce::String()> big, small;
    std::function<void(const juce::File&)> onDrop;
    std::function<void()> onClick;
    void paint(juce::Graphics& g) override {
        auto b = getLocalBounds().toFloat();
        float d = juce::jmin(b.getWidth(), b.getHeight());
        auto r = b.withSizeKeepingCentre(d, d);
        auto c = r.getCentre(); float R = d * 0.5f;
        const float tp = juce::MathConstants<float>::twoPi, hp = juce::MathConstants<float>::halfPi;
        if (Theme::softUI()) {          // pressed into the skin: darker inside, the shade all round the rim
            const bool light = Theme::lightMode();
            g.setColour(juce::Colours::black.withAlpha(light ? 0.03f : 0.16f)); g.fillEllipse(r);
            juce::Graphics::ScopedSaveState ss(g); juce::Path cl; cl.addEllipse(r); g.reduceClipRegion(cl);
            for (int i = 1; i <= 6; ++i) { float k = i / 6.0f; g.setColour(Theme::loC().withAlpha((light ? 0.18f : 0.30f) * (1.0f - k)));
                g.drawEllipse(r.expanded(2.0f).translated(1.5f, 1.5f), 2.0f + 14.0f * k); }
            if (light) { g.setColour(juce::Colours::white.withAlpha(0.6f)); g.drawEllipse(r.reduced(0.5f).translated(-0.8f, -0.8f), 1.0f); }
        } else { g.setColour(Theme::scr()); g.fillEllipse(r); }
        float p = progress ? progress() : -1.0f;
        auto col = Theme::arc(colour ? colour() : Theme::txt());
        const int n = 64;
        float r1 = R - 7.0f, r2s = r1 - juce::jmax(4.0f, R * 0.07f), r2l = r1 - juce::jmax(7.0f, R * 0.12f);
        for (int i = 0; i < n; ++i) {
            float a = i / (float) n * tp - hp; bool lng = i % 8 == 0, lit = p >= 0 && i / (float) n <= p;
            float rr2 = lng ? r2l : r2s;
            g.setColour(lit ? col : Theme::sub().withAlpha(lng ? 0.55f : 0.32f));
            g.drawLine(c.x + std::cos(a) * r1, c.y + std::sin(a) * r1, c.x + std::cos(a) * rr2, c.y + std::sin(a) * rr2, lng ? 2.0f : 1.4f);
        }
        if (p >= 0) {
            float a = p * tp - hp; juce::Point<float> pt(c.x + std::cos(a) * (R - 3.5f), c.y + std::sin(a) * (R - 3.5f));
            g.setColour(col.withAlpha(0.28f)); g.fillEllipse(pt.x - 5.5f, pt.y - 5.5f, 11, 11);
            g.setColour(col); g.fillEllipse(pt.x - 3, pt.y - 3, 6, 6);
        }
        float fr = r2l - juce::jmax(6.0f, R * 0.10f);
        auto face = juce::Rectangle<float>(c.x - fr, c.y - fr, 2 * fr, 2 * fr);
        if (Theme::softUI()) softRaised(g, face, fr, juce::jmax(3.0f, fr * 0.09f), Theme::card()); else { g.setColour(Theme::card()); g.fillEllipse(face); }
        auto bt = big ? big() : juce::String(), st = small ? small() : juce::String();
        if (bt.isNotEmpty()) { g.setColour(Theme::txt()); g.setFont(Theme::font(juce::jlimit(12.0f, 30.0f, fr * 0.46f), 0));
                               g.drawFittedText(bt, face.withTrimmedBottom(st.isEmpty() ? 0.0f : fr * 0.32f).reduced(fr * 0.15f, 0).toNearestInt(), juce::Justification::centred, 1, 0.7f); }
        if (st.isNotEmpty()) { g.setColour(p >= 0 ? Theme::ink(col) : Theme::sub()); g.setFont(Theme::softUI() ? Theme::mono(juce::jlimit(7.5f, 9.5f, fr * 0.15f)) : Theme::font(juce::jlimit(7.0f, 9.5f, fr * 0.15f), 2));
                               auto sr = bt.isEmpty() ? face : face.withTrimmedTop(fr * 1.12f).withHeight(fr * 0.32f);
                               g.drawFittedText(st, sr.reduced(fr * 0.2f, 0).toNearestInt(), juce::Justification::centred, 1, 0.7f); }
        if (dragOver) { g.setColour(Theme::amber()); g.drawEllipse(r.reduced(1.0f), 2.0f); }
    }
    void mouseUp(const juce::MouseEvent& e) override { if (onClick && getLocalBounds().contains(e.getPosition())) onClick(); }
    bool isInterestedInFileDrag(const juce::StringArray&) override { return onDrop != nullptr; }
    void fileDragEnter(const juce::StringArray&, int, int) override { dragOver = true; repaint(); }
    void fileDragExit(const juce::StringArray&) override { dragOver = false; repaint(); }
    void filesDropped(const juce::StringArray& files, int, int) override { dragOver = false; repaint(); if (onDrop && files.size() > 0) onDrop(juce::File(files[0])); }
private:
    bool dragOver = false;
};

// ===================================================================== one strip
// 2.1: the dial, round REC / PLAY, Clear · 1× · File, PAN and SEND side by side, a wide volume fader, M S cue ROOM.
// Every control as before (the same IDs: MIDI learn, the phone remote).
class StripView : public juce::Component {
public:
    StripView(Canvas& cv, int s_) : c(cv), s(s_) {
        getProperties().set("softShades", true);
        auto& m = c.model();
        auto add = [this](juce::Component* x) { kids.add(x); addAndMakeVisible(x); return x; };
        head = new Pill("", [] { return juce::Colours::transparentBlack; }, 9.0f, 8.0f);
        head->onClick = [this] { c.model().select(s); };
        add(head); head->setComponentID("strip" + juce::String(s) + ":select");
        tag = textPill(kids, this, "", 8.0f); tag->weight = 2; tag->mono = true;
        tag->textColour = [] { return Theme::sub(); };
        dial = new LoopDial(); add(dial);
        dial->colour = [this] { int st = trackState(); return s >= 4 && (st == 2 || st == 7) ? Theme::red() : Theme::strip(s); };
        dial->onClick = [this] { c.model().select(s); };
        if (s >= 4) {
            int k = s - 4;
            tag->dynText = [this, k] { int v = (int) c.model().get("src" + std::to_string(k + 1)); return U("FROM LIVE ") + juce::String(juce::jlimit(1, 4, v)) + U(" ▾"); };
            tag->onClick = [this, k] { juce::PopupMenu pm; int cur = (int) c.model().get("src" + std::to_string(k + 1));
                for (int i = 1; i <= 4; ++i) pm.addItem(i, "from LIVE " + juce::String(i), true, i == cur);
                pm.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(tag), [this, k](int r) { if (r > 0) c.model().set("src" + std::to_string(k + 1), r); }); };
            tag->setComponentID("p:src" + juce::String(k + 1));
            dial->onDrop = [this, k](const juce::File& f) { c.requestImport(f, k + 1); };
            dial->progress = [this] { int st = trackState(); return st == 2 || st == 3 || st == 5 || st == 7 ? loopProgress() : -1.0f; };
            dial->big = [this] { int st = trackState(); if (st == 0) return juce::String(); if (st == 2 || st == 3 || st == 5 || st == 7) return barBeat(); return juce::String(); };
            dial->small = [this] { int st = trackState(); int L = loopBars();
                if (st == 2 || st == 7) return juce::String("REC"); if (st == 3) return juce::String(L) + (L == 1 ? " BAR" : " BARS");
                return juce::String(STATE_NAMES[juce::jlimit(0, 10, st)]); };
            auto press = [this, k](Pill* p, std::string cmd) {
                p->onClick = [this, cmd, k] { c.model().press("st_looper", cmd + std::to_string(k + 1)); };
                p->setComponentID("trk" + juce::String(k + 1) + ":" + juce::String(cmd)); };
            rec = new Pill("", [] { return Theme::red(); }, 10.5f, 30.0f); rec->tint = true; rec->icon = 3;
            rec->onFn = [this] { int st = trackState(); return st == 2 || st == 7 || st == 6 || st == 4; };
            rec->solidFn = [this] { int st = trackState(); return st == 2 || st == 7; };
            press(rec, "rec"); add(rec);
            tog = new Pill("", [] { return Theme::txt(); }, 10.5f, 30.0f); tog->tint = true;
            tog->iconFn = [this] { return trackState() == 3 ? 2 : 1; };
            tog->onFn = [this] { return trackState() == 3; };
            tog->textColour = [this] { return trackState() == 3 ? Theme::ink(Theme::strip(s)) : Theme::txt(); };
            press(tog, "tog"); add(tog);
            clr = textPill(kids, this, "Clear"); press(clr, "clr");
            spd = textPill(kids, this, U("1×")); press(spd, "spd");
            spd->dynText = [this, k] { const char* S[4] = { "1×", "½×", "2×", "◀" }; int v = (int) c.snap("spdk"); return U(S[(v >> (2 * k)) & 3]); };
            file = textPill(kids, this, "File");
            file->onClick = [this, k] { c.importInto(k + 1); }; file->setComponentID("trk" + juce::String(k + 1) + ":file");
        } else {
            tag->dynText = [this] { bool syn = c.host.synthInto > 0 && c.host.synthInto == s; auto ph = c.host.phoneOnLive(s + 1);
                return (syn ? juce::String("SYNTH") : ph.isNotEmpty() ? U("PHONE") : "IN " + juce::String(c.host.inputCh[s])) + U(" ▾"); };
            tag->onClick = [this] { c.openSetup(true); };
            dial->progress = [this] { return inLevel; };
            dial->big = [this] {
                if (s == 0) { float p = c.snap("pitch"); static const char* N[12] = { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };
                              if (p > 20) { int n = (int) std::floor(p + 0.5); return juce::String(N[n % 12]) + juce::String(n / 12 - 1); } }
                return juce::String(); };
            dial->small = [this] {
                bool syn = c.host.synthInto > 0 && c.host.synthInto == s;
                if (s == 0) { float tp = c.snap("tn_pitch"); if (tp > 0) { float cents = (tp - std::floor(tp + 0.5f)) * 100.0f;
                    return juce::String(cents >= 0 ? "+" : "") + juce::String((int) std::round(cents)) + U("¢"); } }
                return syn ? juce::String("SYNTH") : juce::String("INPUT"); };
            tune = textPill(kids, this, "Tune");
            tune->textColour = [this] { return c.model().get("tn_amt") > 0 ? Theme::ink(Theme::fx("tun")) : Theme::txt().withAlpha(0.78f); };
            tune->onClick = [this] { auto& ct = cardTable(); for (int i = 0; i < (int) ct.size(); ++i) if (juce::String(ct[(size_t) i].key) == "tun") {
                if (!c.host.visibleCards.contains("tun")) c.host.visibleCards.add("tun"); c.showCard(i); } };
            fxb = textPill(kids, this, U("Effects ▸")); fxb->onClick = [this] { c.model().select(s); };
            input = textPill(kids, this, U("Input")); input->onClick = [this] { c.openSetup(true); };
        }
        auto* pn = new Knob([&m, this] { return m.get("pan" + std::to_string(s)); }, [&m, this](double v) { m.set("pan" + std::to_string(s), v); },
                            -50, 50, 0, [this] { return Theme::strip(s); });
        add(pn); pn->setComponentID("p:pan" + juce::String(s)); pan = pn;
        // SEND: how much of this strip goes into the effect open below
        send = new Knob([this] { auto id = sendId(); return id.empty() ? 0.0 : c.model().get(id); },
                        [this](double v) { auto id = sendId(); if (!id.empty()) c.model().set(id, v); }, 0, 100, 0, [this] { return Theme::strip(s); });
        add(send);
        auto tg = [&](const juce::String& t, const char* key, ColourFn on, int seg) {
            std::string id = key + std::to_string(s);
            auto* p = new Pill(t, [this, id, on] { return c.model().get(id) > 0.5 ? on() : Theme::btn(); }, 10.0f, 10.0f);
            p->tint = true; juce::ignoreUnused(seg); kids.add(p); addAndMakeVisible(p);
            p->onClick = [this, id] { c.model().set(id, c.model().get(id) > 0.5 ? 0 : 1); };
            p->setComponentID("p:" + juce::String(id)); return p; };
        mute = tg("M", "mute", [] { return Theme::red(); }, 1);
        solo = tg("S", "solo", [] { return Theme::blue(); }, 2);
        cue = tg("", "cue", [] { return Theme::amber(); }, 2); cue->icon = 5;
        room = tg("Room", "room", [this] { return Theme::strip(s); }, 3);
        auto* fd = new Fader([&m, this] { return m.get("vol" + std::to_string(s)); }, [&m, this](double v) { m.set("vol" + std::to_string(s), v); }, 0, 100, 71);
        fd->horiz = true; fd->col = [this] { return Theme::strip(s); };
        add(fd); fd->setComponentID("p:vol" + juce::String(s)); fader = fd;
        meter = new Meter([this] { return c.engine().peak("ch" + std::to_string(s)); }, false);
        add(meter);
    }
    ~StripView() override { kids.clear(true); }
    int trackState() const { if (s < 4) return 0; int k = s - 4; float pack = c.snap(k < 4 ? "statA" : "statB"); return ((int) pack >> (4 * (k % 4))) & 15; }
    int loopBars() const { int L = (int) c.snap("loopbars"); return L > 0 ? L : juce::jmax(1, (int) c.model().get("bars")); }
    int beatsPerBar() const { return juce::jmax(1, (int) c.model().get("beats")); }
    float loopProgress() const {
        int L = loopBars(), B = beatsPerBar(); int bar = juce::jmax(1, (int) c.snap("barno")), beat = juce::jlimit(1, B, (int) c.snap("beatno"));
        int pos = ((bar - 1) % L) * B + (beat - 1);
        return (pos + 1) / (float) (L * B);
    }
    juce::String barBeat() const {
        int L = loopBars(); int bar = juce::jmax(1, (int) c.snap("barno")), beat = juce::jmax(1, (int) c.snap("beatno"));
        return juce::String((bar - 1) % L + 1) + "." + juce::String(beat);
    }
    std::string sendId() const {
        auto key = c.focusFx(); if (key.isEmpty()) return {};
        auto id = Model::stripParam(s, key.toStdString());
        return !id.empty() && c.model().def(id) != nullptr ? id : std::string();
    }
    void resized() override {
        const int w = getWidth(), h = getHeight();
        nr = w < 170;
        const bool soft = Theme::softUI();
        const int P = nr ? (soft ? 12 : 10) : (soft ? 22 : 16), iw = w - 2 * P, x = P;
        int y = soft ? P + 2 : P;
        head->setBounds(0, 0, w, P + 24);
        headR = { x, y, iw, 22 };
        auto tf = Theme::softUI() ? Theme::mono(8.0f) : Theme::font(8.5f, 2);
        auto ttx = tag->dynText ? tag->dynText() : tag->text;
        int tw = (int) juce::GlyphArrangement::getStringWidth(tf, Theme::softUI() ? ttx.toUpperCase() : ttx) + 18;
        if (!nr && tw < iw - 62) { tag->setBounds(x + iw - tw + 6, y, tw, 22); y += 22 + 6; }
        else { tag->setBounds(x - 4, y + 21, juce::jmin(iw + 8, tw), 18); y += 22 + 18 + 8; }
        // from the bottom: M S cue ROOM, the fader (with its meter), the knobs
        int fb = nr ? 30 : (soft ? 32 : 34), gap = nr ? 4 : 6, by;
        if (nr) { by = h - P - 2 * fb - 6; int a = iw / 2;
                  mute->setBounds(x, by, a, fb); solo->setBounds(x + a, by, iw - a, fb);
                  cue->setBounds(x, by + fb + 6, a, fb); room->setBounds(x + a, by + fb + 6, iw - a, fb); room->text = room->getWidth() < 44 ? "Rm" : "Room"; }
        else { by = h - P - fb; int a = (iw - 3 * gap) * 2 / 9, rw = iw - 3 * a - 3 * gap;
               mute->setBounds(x, by, a, fb); solo->setBounds(x + a + gap, by, a, fb); cue->setBounds(x + 2 * (a + gap), by, a, fb); room->setBounds(x + 3 * (a + gap), by, rw, fb); room->text = rw < 44 ? "Rm" : "Room"; }
        int fh = 28, fy = by - 14 - fh;
        fader->setBounds(x - 2, fy, iw + 4, fh);
        meter->setBounds(x + 8, fy + fh + 3, iw - 16, 3);
        dbR = { x, fy - 20, iw, 18 };
        int ks = juce::jmin(iw / 2 - 4, juce::jlimit(44, 94, (int) (iw * (nr ? 0.46f : 0.38f)))), ky = dbR.getY() - 8 - 15 - ks;
        int c1 = x + iw / 4, c2 = x + iw * 3 / 4;
        if (nr) { c1 = x + iw / 4 + 2; c2 = x + iw * 3 / 4 - 2; }
        pan->setBounds(c1 - ks / 2, ky, ks, ks); send->setBounds(c2 - ks / 2, ky, ks, ks);
        panLabelR = { c1 - 40, ky + ks + 2, 80, 14 }; sendLabelR = { c2 - 40, ky + ks + 2, 80, 14 };
        // the top: the dial, REC / PLAY, the text buttons - centred in what is left
        int top = y, bottom = ky - 14, avail = bottom - top;
        int bs = s >= 4 ? juce::jlimit(48, 70, (int) (iw * 0.34f)) : 0;
        int rowH = 26, gapB = s >= 4 ? (soft && !nr ? 12 : 10) : 0, gapD = soft && !nr ? 16 : 10, topGap = soft && !nr ? 8 : 0;
        if (avail - topGap - (bs + gapB + gapD + rowH) < 56) {      // a short strip: tighter, smaller keys, so nothing ever lands on the knobs
            topGap = 0; gapB = 6; gapD = 6;
            if (s >= 4) bs = juce::jlimit(30, bs, (avail - 56 - gapB - gapD - rowH));
        }
        int ds = juce::jlimit(40, juce::jmin(iw, soft ? 176 : 196), avail - topGap - (bs + gapB + gapD + rowH));
        if (ds > iw) ds = iw;
        int total = topGap + ds + gapD + (s >= 4 ? bs + gapB : 0) + rowH;
        int y0 = soft ? top + topGap + juce::jmin(16, juce::jmax(0, (avail - total) / 3)) : top + juce::jmax(0, (avail - total) / 2);
        dial->setBounds(x + (iw - ds) / 2, y0, ds, ds); y0 += ds + gapD;
        if (s >= 4) {
            int gg = nr ? 6 : 20; if (bs + gg + (int) (bs * 0.73f) > iw) bs = (int) ((iw - gg) / 1.73f);
            int ps = juce::jmax(28, (int) (bs * 0.73f)), tot = bs + gg + ps, x0 = x + (iw - tot) / 2;
            rec->setBounds(x0, y0, bs, bs); tog->setBounds(x0 + bs + gg, y0 + (bs - ps) / 2, ps, ps); y0 += bs + gapB;
            int a = iw / 3;
            clr->setBounds(x, y0, a, rowH); spd->setBounds(x + a, y0, iw - 2 * a, rowH); file->setBounds(x + iw - a, y0, a, rowH);
            clr->text = nr ? U("✕") : "Clear"; file->text = nr ? U("File") : "File";
        } else {
            int a = iw / 3;
            if (nr) { input->setVisible(false); tune->setBounds(x, y0, iw / 2, rowH); fxb->setBounds(x + iw / 2, y0, iw - iw / 2, rowH); fxb->text = "FX"; }
            else { input->setVisible(true); input->setBounds(x, y0, a, rowH); tune->setBounds(x + a, y0, iw - 2 * a, rowH); fxb->setBounds(x + iw - a, y0, a, rowH); fxb->text = U("FX ▸"); }
        }
    }
    juce::String name() const {
        if (nr) return s < 4 ? "Live " + juce::String(s + 1) : "Track " + juce::String(s - 3);
        return s < 4 ? "Live " + juce::String(s + 1) : "Track " + juce::String(s - 3); }
    void update() {
        if (meter) meter->update();
        if (s < 4) { float pk = c.engine().peak("live_in" + std::to_string(s + 1)); float db = juce::Decibels::gainToDecibels(pk, -60.0f);
                     float t = juce::jlimit(0.0f, 1.0f, (db + 54.0f) / 54.0f); inLevel = juce::jmax(t, inLevel * 0.9f); if (inLevel < 0.02f) inLevel = -1.0f; }
        if (send) send->enabled = !sendId().empty();
        repaint();
        for (auto* kd : kids) kd->repaint();
    }
    void paint(juce::Graphics& g) override {
        auto r = getLocalBounds().toFloat();
        drawPanelFace(g, r, 16.0f);      // (its shade: drawn by the page under it)
        drawSoftShades(g, *this);
        bool empty = s >= 4 && trackState() == 0;
        if (!Theme::softUI()) { juce::Graphics::ScopedSaveState ss(g); juce::Path clip; clip.addRoundedRectangle(r, 16.0f); g.reduceClipRegion(clip);
          auto col = Theme::strip(s).withMultipliedAlpha(empty ? 0.45f : 1.0f);
          g.setGradientFill(juce::ColourGradient(col, 0, 0, col.withAlpha(col.getFloatAlpha() * 0.33f), r.getWidth(), 0, false)); g.fillRect(0.0f, 0.0f, r.getWidth(), 3.0f); }
        auto& m = c.model();
        auto col = Theme::strip(s);
        softLed(g, { (float) headR.getX() + 4.0f, (float) headR.getCentreY() }, 3.0f, col, !empty);
        auto nf = Theme::font(nr ? 12.0f : 13.5f, 2);
        int nwid = juce::jmin(headR.getWidth() - 14, (int) juce::GlyphArrangement::getStringWidth(nf, name()) + 4);
        g.setColour(Theme::txt()); g.setFont(nf); g.drawText(name(), headR.withTrimmedLeft(14).withWidth(nwid), juce::Justification::centredLeft);
        mlabel(g, "PAN", panLabelR, 8.0f, Theme::sub(), juce::Justification::centred);
        auto key = c.focusFx(); juce::String sl = "SEND";
        if (key.isNotEmpty() && !sendId().empty()) for (auto& d : cardTable()) if (key == d.key) { sl = U(d.name); break; }
        mlabel(g, sl, sendLabelR, 8.0f, send && send->enabled ? Theme::sub() : Theme::off(), juce::Justification::centred);
        double db = Fader::volToDb(m.get("vol" + std::to_string(s))); if (std::abs(db) < 0.15) db = 0;
        juce::String dt = db < -90 ? juce::String(U("−∞")) : (db > 0.05 ? "+" : (db < -0.05 ? U("−") : juce::String())) + juce::String(std::abs(db), 1);
        mlabel(g, "VOL", dbR, 8.0f, Theme::sub());
        label(g, dt + " dB", dbR, nr ? 10.5f : 11.5f, Theme::txt(), 1, juce::Justification::centredRight);
    }
    void paintOverChildren(juce::Graphics& g) override {
        if (c.model().selected != s) return;
        if (Theme::softUI()) { auto col = Theme::strip(s); float bw = getWidth() * 0.34f;
            auto br = juce::Rectangle<float>((getWidth() - bw) * 0.5f, 5.0f, bw, 3.0f);
            g.setColour(col.withAlpha(0.3f)); g.fillRoundedRectangle(br.expanded(2.0f), 3.0f); g.setColour(col); g.fillRoundedRectangle(br, 1.5f); return; }
        g.setColour(Theme::strip(s).withAlpha(0.85f)); g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(1.0f), 15.0f, 2.0f);
    }
private:
    Canvas& c; int s; bool nr = false; float inLevel = -1.0f;
    juce::OwnedArray<juce::Component> kids;
    Pill *head = nullptr, *tag = nullptr, *rec = nullptr, *tog = nullptr, *clr = nullptr, *spd = nullptr, *file = nullptr, *mute = nullptr, *solo = nullptr, *cue = nullptr, *room = nullptr,
         *input = nullptr, *fxb = nullptr, *tune = nullptr;
    LoopDial* dial = nullptr; Meter* meter = nullptr; Knob* send = nullptr;
    juce::Component *fader = nullptr, *pan = nullptr;
    juce::Rectangle<int> headR, panLabelR, sendLabelR, dbR;
};

// ===================================================================== 1.6: the MASTER strip (beside the tracks)
class MasterView : public juce::Component {
public:
    explicit MasterView(Canvas& cv) : c(cv) {
        getProperties().set("softShades", true);
        auto& m = c.model();
        rec = new Pill("REC SHOW", [] { return Theme::red(); }, 9.0f, 12.0f); rec->tint = true; rec->icon = 3;
        rec->onFn = [] { return true; };
        rec->solidFn = [this] { return c.host.isRecording(); };
        rec->dynText = [this] { return c.host.isRecording() ? juce::String(Theme::softUI() ? "Stop" : "STOP") : juce::String(Theme::softUI() ? "Rec show" : "REC SHOW"); };
        rec->onClick = [this] { c.doRecShow(); }; rec->setComponentID("t:recshow");
        kids.add(rec); addAndMakeVisible(rec);
        master = new Knob([&m] { return m.get("master"); }, [&m](double v) { m.set("master", v); }, 0, 100, 75, [] { return Theme::blue(); });
        master->setComponentID("p:master"); kids.add(master); addAndMakeVisible(master);
        glue = new Knob([&m] { return m.get("glue"); }, [&m](double v) { m.set("glue", v); }, 0, 100, 25, [] { return Theme::amber(); });
        glue->setComponentID("p:glue"); kids.add(glue); addAndMakeVisible(glue);
        for (auto* mt : { new Meter([this] { return c.engine().peak("glue_gr"); }, true), new Meter([this] { return c.engine().peak("live_in1"); }, true),
                          new Meter([this] { return c.engine().peak("mainL"); }, true), new Meter([this] { return c.engine().peak("mainR"); }, true) }) {
            meters.add(mt); addAndMakeVisible(mt); }
    }
    ~MasterView() override { meters.clear(true); kids.clear(true); }
    void resized() override {
        int w = getWidth(), h = getHeight(), P = 12, iw = w - 2 * P;
        rec->setBounds(P, Theme::softUI() ? 44 : 40, iw, 40);
        int ks = juce::jmin(iw - 10, h > 440 ? 80 : 66);
        master->setBounds((w - ks) / 2, 112, ks, ks);
        int gs = juce::jmin(iw - 30, 54), gy = 112 + ks + 26;
        glue->setBounds((w - gs) / 2, gy, gs, gs);
        meters[0]->setBounds((w + gs) / 2 + 4, gy + 6, 4, gs - 12);           // how much the glue holds back
        int my = gy + gs + 28, mh = juce::jmax(40, h - my - 46);
        if (Theme::softUI()) { mh = juce::jlimit(40, 120, h - my - 60); my = h - 52 - mh; }
        meters[1]->setBounds(w / 2 - 26, my, 6, mh);
        meters[2]->setBounds(w / 2 + 14, my, 5, mh); meters[3]->setBounds(w / 2 + 21, my, 5, mh);
        meterLabelY = my + mh + 6; glueLabelY = gy + gs + 4; masterLabelY = 112 + ks + 4;
    }
    void update() { for (auto* mt : meters) mt->update(); repaint(); for (auto* k : kids) k->repaint(); }
    void paint(juce::Graphics& g) override {
        auto r = getLocalBounds().toFloat();
        drawPanelFace(g, r, 16.0f);      // (its shade: drawn by the page under it)
        int w = getWidth();
        if (Theme::softUI()) {            // 2.1: as the design - Master · OUT 1-2, the small labels, the meters in a well
            drawSoftShades(g, *this);
            label(g, "Master", { 16, 14, w - 32, 22 }, 13.5f, Theme::txt(), 2);
            mlabel(g, U("OUT 1–2"), { 16, 14, w - 32, 22 }, 7.5f, Theme::sub(), juce::Justification::centredRight);
            double sec = c.host.recordSeconds();
            mlabel(g, juce::String::formatted("%02d:%02d", (int) sec / 60, (int) sec % 60), { 0, 86, w, 16 }, 8.5f, Theme::sub(), juce::Justification::centred);
            mlabel(g, "MASTER", { 0, masterLabelY + 2, w, 14 }, 7.5f, Theme::sub(), juce::Justification::centred);
            mlabel(g, "GLUE", { 0, glueLabelY + 2, w, 14 }, 7.5f, Theme::sub(), juce::Justification::centred);
            auto mw = juce::Rectangle<int>(meters[1]->getX() - 10, meters[1]->getY() - 8, meters[3]->getRight() - meters[1]->getX() + 20, meters[1]->getHeight() + 16);
            softWell(g, mw.toFloat(), 10.0f);
            mlabel(g, U("IN · OUT · CPU ") + juce::String((int) std::round(c.engine().cpu.load() * 100)) + "%", { 0, getHeight() - 26, w, 14 }, 7.0f, Theme::sub(), juce::Justification::centred);
            return;
        }
        { juce::Graphics::ScopedSaveState ss(g); juce::Path clip; clip.addRoundedRectangle(r, 16.0f); g.reduceClipRegion(clip);
          g.setGradientFill(juce::ColourGradient(Theme::txt().withAlpha(0.5f), 0, 0, Theme::txt().withAlpha(0.12f), r.getWidth(), 0, false)); g.fillRect(0.0f, 0.0f, r.getWidth(), 3.0f); }
        label(g, "MASTER", { 0, 10, w, 22 }, 12.5f, Theme::txt(), 2, juce::Justification::centred);
        double sec = c.host.recordSeconds();
        label(g, juce::String::formatted("%02d:%02d", (int) sec / 60, (int) sec % 60), { 0, 84, w, 18 }, 10.5f, Theme::sub(), 2, juce::Justification::centred);
        label(g, "MASTER", { 0, masterLabelY, w, 14 }, 8.0f, Theme::sub(), 2, juce::Justification::centred);
        label(g, "GLUE", { 0, glueLabelY, w, 14 }, 8.0f, Theme::sub(), 2, juce::Justification::centred);
        label(g, "IN", { w / 2 - 41, meterLabelY, 36, 12 }, 7.5f, Theme::sub(), 2, juce::Justification::centred);
        label(g, "OUT", { w / 2 + 5, meterLabelY, 36, 12 }, 7.5f, Theme::sub(), 2, juce::Justification::centred);
        label(g, "CPU " + juce::String((int) std::round(c.engine().cpu.load() * 100)) + " %", { 0, getHeight() - 24, w, 14 }, 7.5f, Theme::sub(), 1, juce::Justification::centred);
    }
private:
    Canvas& c; juce::OwnedArray<juce::Component> kids; juce::OwnedArray<Meter> meters;
    Pill* rec = nullptr; Knob *master = nullptr, *glue = nullptr;
    int meterLabelY = 0, glueLabelY = 0, masterLabelY = 0;
};


// ===================================================================== 2.4: BAND EQ - the strip's EQ drawn: five bands you drag
// (it is the mixing desk's EQ behind every strip: high-pass, low shelf, two bells, high shelf)
class EqGraph : public juce::Component, private juce::Timer {
public:
    explicit EqGraph(Canvas& cv) : c(cv) { startTimerHz(20); setMouseCursor(juce::MouseCursor::CrosshairCursor); }
    struct Band { const char* name; const char* f; const char* g; const char* q; };   // g / q may be empty
    static const std::vector<Band>& bands() { static const std::vector<Band> B = {
        { "Low cut", "hp", "", "" }, { "Low", "lsf", "lsg", "" }, { "Bell 1", "pkf", "pkg", "pkq" }, { "Bell 2", "p2f", "p2g", "p2q" }, { "High", "hsf", "hsg", "" } }; return B; }
    int strip() const { return c.model().selected; }
    std::string id(const char* f) const { return std::string("mx_") + f + std::to_string(strip()); }
    double get(const char* f) const { return c.model().get(id(f)); }
    void set(const char* f, double v) { c.model().set(id(f), v); }
    juce::Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced(2.0f).withTrimmedTop(24.0f); }
    float xOf(double hz) const { auto r = plot(); return r.getX() + r.getWidth() * (float) (std::log(juce::jlimit(20.0, 20000.0, hz) / 20.0) / std::log(1000.0)); }
    double hzOf(float x) const { auto r = plot(); return 20.0 * std::pow(1000.0, juce::jlimit(0.0, 1.0, (double) ((x - r.getX()) / r.getWidth()))); }
    float yOf(double db) const { auto r = plot(); return r.getCentreY() - (float) (db / 18.0) * r.getHeight() * 0.5f; }
    double dbOf(float y) const { auto r = plot(); return juce::jlimit(-15.0, 15.0, (r.getCentreY() - y) / (r.getHeight() * 0.5) * 18.0); }
    juce::Point<float> nodeAt(int b) const {
        auto& B = bands()[(size_t) b];
        double f = get(B.f); if (b == 0 && f < 1) f = 20;
        return { xOf(f), B.g[0] ? yOf(get(B.g)) : yOf(0) };
    }
    double response(double hz) const {
        const double sr = 48000; std::vector<Biquad> fs;
        auto add = [&](Biquad q) { fs.push_back(q); };
        if (get("hp") > 0) { Biquad q; q.highpass(sr, get("hp"), 0.707); add(q); }
        if (std::abs(get("lsg")) > 0.01) { Biquad q; q.lowShelf(sr, get("lsf"), get("lsg")); add(q); }
        if (std::abs(get("pkg")) > 0.01) { Biquad q; q.peak(sr, get("pkf"), get("pkq"), get("pkg")); add(q); }
        if (std::abs(get("p2g")) > 0.01) { Biquad q; q.peak(sr, get("p2f"), get("p2q"), get("p2g")); add(q); }
        if (std::abs(get("hsg")) > 0.01) { Biquad q; q.highShelf(sr, get("hsf"), get("hsg")); add(q); }
        std::complex<double> h(1, 0), z = std::polar(1.0, -2 * M_PI * hz / sr), z2 = z * z;
        for (auto& q : fs) h *= ((double) q.b0 + (double) q.b1 * z + (double) q.b2 * z2) / (1.0 + (double) q.a1 * z + (double) q.a2 * z2);
        return 20 * std::log10(std::max(1e-9, std::abs(h)));
    }
    void paint(juce::Graphics& g) override {
        auto r = plot(); auto col = Theme::fx("eq");
        if (Theme::softUI()) softWell(g, r, 18.0f); else { g.setColour(Theme::scr()); g.fillRoundedRectangle(r, 10.0f); }
        { juce::Graphics::ScopedSaveState ss(g); juce::Path cl; cl.addRoundedRectangle(r, 18.0f); g.reduceClipRegion(cl);
          // the grid: octaves and the dB lines
          for (double f : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 }) { g.setColour(Theme::sub().withAlpha(f == 100 || f == 1000 || f == 10000 ? 0.22f : 0.10f)); g.fillRect(xOf(f) - 0.5f, r.getY(), 1.0f, r.getHeight()); }
          for (int db : { -12, -6, 0, 6, 12 }) { g.setColour(Theme::sub().withAlpha(db == 0 ? 0.28f : 0.10f)); g.fillRect(r.getX(), yOf(db) - 0.5f, r.getWidth(), 1.0f); }
          g.setColour(Theme::sub()); g.setFont(Theme::mono(7.0f));
          for (auto p : { std::pair<double, const char*> { 100, "100" }, { 1000, "1K" }, { 10000, "10K" } }) g.drawText(p.second, juce::Rectangle<float>(xOf(p.first) + 4, r.getBottom() - 16, 40, 12), juce::Justification::centredLeft);
          for (int db : { -12, 12 }) g.drawText((db > 0 ? "+" : "") + juce::String(db), juce::Rectangle<float>(r.getX() + 8, yOf(db) - 13, 40, 12), juce::Justification::centredLeft);
          // the curve, lit from below the skin
          juce::Path p, fill; const int N = 220;
          for (int i = 0; i <= N; ++i) { float x = r.getX() + r.getWidth() * i / (float) N; float y = juce::jlimit(r.getY() + 2, r.getBottom() - 2, yOf(response(hzOf(x))));
                                         if (i == 0) { p.startNewSubPath(x, y); fill.startNewSubPath(x, yOf(0)); } p.lineTo(x, y); fill.lineTo(x, y); }
          fill.lineTo(r.getRight(), yOf(0)); fill.closeSubPath();
          g.setColour(col.withAlpha(0.14f)); g.fillPath(fill);
          for (int i = 4; i >= 1; --i) { g.setColour(col.withAlpha(0.06f * (5 - i))); g.strokePath(p, juce::PathStrokeType(2.0f + i * 2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); }
          g.setColour(col); g.strokePath(p, juce::PathStrokeType(2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        // the five dots
        for (int b = 0; b < (int) bands().size(); ++b) {
            auto n = nodeAt(b); bool off = b == 0 ? get("hp") <= 0 : std::abs(get(bands()[(size_t) b].g)) < 0.01;
            bool sel = b == selBand;
            float rad = sel ? 11.0f : 9.0f;
            auto k = juce::Rectangle<float>(n.x - rad, n.y - rad, rad * 2, rad * 2);
            if (Theme::softUI()) { if (b == dragBand) { softFace(g, k, rad, Theme::btn()); softInset(g, k, rad, 2.5f); } else softRaised(g, k, rad, 3.0f, Theme::btn()); }
            else { g.setColour(Theme::btn()); g.fillEllipse(k); }
            softLed(g, n, 3.0f, col, !off || sel);
            g.setColour(off ? Theme::sub() : Theme::txt()); g.setFont(Theme::font(7.5f, 2));
            g.drawText(juce::String(b + 1), juce::Rectangle<float>(n.x - 20, n.y + rad + 1, 40, 12), juce::Justification::centred);
        }
        // the selected band, in words
        auto& B = bands()[(size_t) selBand];
        juce::String line = juce::String(B.name) + "   " + fmtHz(get(B.f), selBand == 0);
        if (B.g[0]) line << "   " << (get(B.g) > 0.05 ? "+" : "") << juce::String(get(B.g), 1) << " dB";
        if (B.q[0]) line << "   Q " << juce::String(get(B.q), 2);
        g.setColour(Theme::txt()); g.setFont(Theme::font(10.5f, 1)); g.drawText(line, getLocalBounds().withHeight(20), juce::Justification::centredLeft);
        g.setColour(Theme::sub()); g.setFont(Theme::mono(7.5f));
        g.drawText(U(B.q[0] ? "DRAG · SCROLL OR PINCH FOR Q · DOUBLE-TAP RESETS" : "DRAG · DOUBLE-TAP RESETS"), getLocalBounds().withHeight(20), juce::Justification::centredRight);
    }
    static juce::String fmtHz(double f, bool cut) { if (cut && f < 1) return "off"; return f >= 1000 ? juce::String(f / 1000.0, f >= 10000 ? 1 : 2) + " kHz" : juce::String((int) std::round(f)) + " Hz"; }
    int bandAt(juce::Point<float> p) const { int best = -1; float bd = 24.0f * 24.0f; for (int b = 0; b < (int) bands().size(); ++b) { float d = nodeAt(b).getDistanceSquaredFrom(p); if (d < bd) { bd = d; best = b; } } return best; }
    void mouseDown(const juce::MouseEvent& e) override { setViewportIgnoreDragFlag(true); int b = bandAt(e.position); if (b >= 0) { selBand = dragBand = b; } else dragBand = -1; repaint(); }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (dragBand < 0) return;
        auto& B = bands()[(size_t) dragBand]; auto* d = c.model().def(id(B.f)); if (d == nullptr) return;
        double f = hzOf(e.position.x);
        if (dragBand == 0) set(B.f, f < 25 ? 0.0 : juce::jlimit(d->lo, d->hi, f));
        else set(B.f, juce::jlimit(d->lo, d->hi, f));
        if (B.g[0]) set(B.g, std::round(dbOf(e.position.y) * 10.0) / 10.0);
        repaint();
    }
    void mouseUp(const juce::MouseEvent&) override { dragBand = -1; repaint(); }
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        int b = bandAt(e.position); if (b < 0) return; auto& B = bands()[(size_t) b];
        if (auto* d = c.model().def(id(B.f))) set(B.f, d->def);
        if (B.g[0]) set(B.g, 0); if (B.q[0]) set(B.q, 1); repaint();
    }
    void bumpQ(double k) { auto& B = bands()[(size_t) selBand]; if (!B.q[0]) return; set(B.q, juce::jlimit(0.2, 8.0, get(B.q) * k)); repaint(); }
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& w) override { bumpQ(std::pow(2.0, w.deltaY * 1.5)); }
    void mouseMagnify(const juce::MouseEvent&, float s) override { bumpQ(1.0 / juce::jmax(0.2f, s)); }
    bool used(int s) const { auto& m = c.model(); auto k = [&](const char* f) { return m.get(std::string("mx_") + f + std::to_string(s)); };
        return k("hp") > 0 || std::abs(k("lsg")) > 0.01 || std::abs(k("pkg")) > 0.01 || std::abs(k("p2g")) > 0.01 || std::abs(k("hsg")) > 0.01; }
    int selBand = 2, dragBand = -1;
private:
    Canvas& c; int lastStrip = -1;
    void timerCallback() override { if (strip() != lastStrip) { lastStrip = strip(); repaint(); } }
};

// ===================================================================== one effect card
// 1.6: the new design - an on/off switch, the name (tap: presets), what it does, its value; big knobs; the signal line at the bottom
// 2.7: GUITAR's styles - a tap sets the amp and the knobs (then turn them as you like)
static const char* const GTR_STYLE[8] = { "Clean", "Crunch", "Blues", "Rock", "Metal", "Fuzz", "Jazz", "Ambient" };
static const char* const GTR_SAYS[8] = {
    "a clean amp, glassy and round: arpeggios, funk, pop",
    "a warm amp pushed a little: classic rock rhythm",
    "soft, uneven grit that follows how hard you play",
    "a big valve amp turned up: riffs and power chords",
    "tight high gain, the middle scooped: heavy riffs",
    "an octave fuzz, clipped hard: wild solos",
    "warm and dark, the tone rolled off: smooth lines",
    "clean and bright, soft: for long notes with DELAY and SPACE" };
void guitarStyleForShot(Model& m, int v);
static void guitarStyle(Model& m, int v) {
    //                       oct gain tone pick cab
    static const double P[8][5] = { { 0, 18, 62, 45, 70 }, { 0, 45, 55, 40, 80 }, { 0, 55, 45, 35, 85 }, { 0, 70, 55, 40, 85 },
                                    { 0, 88, 60, 50, 90 }, { 55, 85, 40, 20, 75 }, { 0, 12, 25, 30, 80 }, { 0, 25, 70, 20, 60 } };
    v = juce::jlimit(0, 7, v);
    m.set("gtr_style", v); m.set("gtr_oct", P[v][0]); m.set("gtr_gain", P[v][1]); m.set("gtr_tone", P[v][2]); m.set("gtr_pick", P[v][3]); m.set("gtr_cab", P[v][4]);
}

void guitarStyleForShot(Model& m, int v) { guitarStyle(m, v); }
class CardView : public juce::Component {
public:
    CardView(Canvas& cv, const CardDef& d) : c(cv), def(d) {
        getProperties().set("softShades", true);
        auto& m = c.model();
        std::string key = d.key;
        std::map<std::string, std::string> scopeBus = { { "eq", "selsig" }, { "drv", "selsig" }, { "trm", "selsig" }, { "phs", "selsig" }, { "swl", "selsig" },
            { "tun", "live1" }, { "cho", "choL" }, { "dly", "dlyL" }, { "rev", "revL" }, { "fxb", "fxbL" }, { "halo", "haloL" }, { "res", "resL" },
            { "grn", "grnL" }, { "frz", "frzL" }, { "spc", "to_spc" }, { "orb", "to_orb" } };
        for (auto& e : extraFxDefs()) scopeBus[e.key] = "xr_" + std::string(e.key);
        if (scopeBus.count(key)) { scope = new MiniScope(&c.engine().ring(scopeBus[key]), [key] { return Theme::fx(key); }); kids.add(scope); addAndMakeVisible(scope); }
        for (int j = 0; j < (int) d.knobs.size(); ++j) {
            std::string id = d.knobs[(size_t) j].id;
            Knob* kn;
            if (id == "SEND") {
                kn = new Knob([this, key] { auto p = Model::stripParam(c.model().selected, key); return p.empty() ? 0.0 : c.model().get(p); },
                              [this, key](double v) { auto p = Model::stripParam(c.model().selected, key); if (!p.empty()) c.model().set(p, v); },
                              0, 100, 0, [key] { return Theme::fx(key); });
                sendKnob = kn;
            } else {
                auto* pd = m.def(id);
                kn = new Knob([&m, id] { return m.get(id); }, [&m, id](double v) { m.set(id, v); }, pd ? pd->lo : 0, pd ? pd->hi : 100, pd ? pd->def : 0,
                              [key] { return Theme::fx(key); });
            }
            kn->setComponentID(id == "SEND" ? juce::String("send:" + key) : juce::String("p:" + id));
            kids.add(kn); addAndMakeVisible(kn); knobs.push_back(kn);
            labels.push_back({ U(d.knobs[(size_t) j].label), {}, id == "SEND" || juce::String(d.knobs[(size_t) j].label) == "AMOUNT" });
        }
        auto pill = [&](const juce::String& t, ColourFn bg, std::function<void()> f, const juce::String& id) {
            auto* p = new Pill(t, std::move(bg), 8.0f, 8.0f); p->tint = true; p->onClick = std::move(f); p->setComponentID(id);
            kids.add(p); addAndMakeVisible(p); badgePill = p; };
        if (key == "beq") { eqg = new EqGraph(c); kids.add(eqg); addAndMakeVisible(eqg); }
        if (key == "frz") pill("HOLD", [&m] { return m.get("frz_on") > 0.5 ? Theme::fx("frz") : Theme::btn(); }, [&m] { m.set("frz_on", m.get("frz_on") > 0.5 ? 0 : 1); }, "p:frz_on");
        if (key == "pdl") pill("PEDAL", [&m] { return m.get("pdl_down") > 0.5 ? Theme::fx("pdl") : Theme::btn(); }, [&m] { m.set("pdl_down", m.get("pdl_down") > 0.5 ? 0 : 1); }, "p:pdl_down");
        if (key == "fbk") pill("LET GO", [&m] { return m.get("fbk_stop") > 0.5 ? Theme::fx("fbk") : Theme::btn(); },
                               [&m] { m.set("fbk_stop", 1); juce::Timer::callAfterDelay(400, [&m] { m.set("fbk_stop", 0); }); }, "p:fbk_stop");
        if (key == "drm") pill("ON", [&m] { return m.get("drm_on") > 0.5 ? Theme::green() : Theme::btn(); }, [&m] { m.set("drm_on", m.get("drm_on") > 0.5 ? 0 : 1); }, "p:drm_on");
        if (key == "gtr") {
            for (int v = 0; v < 8; ++v) {
                auto* p = new Pill(GTR_STYLE[v], [&m, v] { return (int) std::lround(m.get("gtr_style")) == v ? Theme::fx("gtr") : Theme::btn(); }, 7.5f, 6.0f);
                p->tint = true; p->onClick = [this, &m, v] { guitarStyle(m, v); update(); };
                p->setComponentID("gtr:style" + juce::String(v)); kids.add(p); addAndMakeVisible(p); stylePills.push_back(p);
            }
        }
        if (key == "shd") {
            auto nm = shadowNames();
            for (int v = 0; v < 12; ++v) {
                std::string id = "shd_v" + std::to_string(v);
                auto* p = new Pill(U(nm[(size_t) v].c_str()), [&m, id] { return m.get(id) > 0.5 ? Theme::fx("shd") : Theme::btn(); }, 7.5f, 6.0f);
                p->tint = true; p->onClick = [&m, id] { m.set(id, m.get(id) > 0.5 ? 0 : 1); };
                p->setComponentID("p:" + juce::String(id)); kids.add(p); addAndMakeVisible(p); shadowPills.push_back(p);
            }
        }
    }
    ~CardView() override { kids.clear(true); }
    const char* key() const { return def.key; }
    bool rowMode = false;            // 2.1: one effect open in the effects panel: the header, then its knobs in one row
    int cols() const { int n = (int) knobs.size(); return n <= 4 ? n : n <= 6 ? 3 : n <= 8 ? 4 : 5; }
    int minWidth() const { return cols() * 64 + 30; }
    float weight() const { return juce::jmax(1.0f, cols() / 3.0f); }
    void update() { repaint(); for (auto* k : kids) k->repaint(); }
    // on / off for the strip the SEND knobs edit (TUNE: its amount; DRUMS: on); the level comes back when switched on again
    bool isOn() const {
        juce::String key = def.key; auto& m = c.model();
        if (key == "tun") return m.get("tn_amt") > 0;
        if (key == "drm") return m.get("drm_on") > 0.5;
        if (key == "beq") return eqg != nullptr && eqg->used(m.selected);
        auto p = Model::stripParam(m.selected, def.key);
        return !p.empty() && m.def(p) != nullptr && m.get(p) > 0.5;
    }
    void toggle() {
        juce::String key = def.key; auto& m = c.model();
        if (key == "drm") { m.set("drm_on", m.get("drm_on") > 0.5 ? 0 : 1); return; }
        if (key == "beq") {          // off: flat (and kept, to come back); on: what it was
            const char* G[5] = { "hp", "lsg", "pkg", "p2g", "hsg" }; int st = m.selected;
            if (isOn()) { for (auto* f : G) { auto id = std::string("mx_") + f + std::to_string(st); eqSaved[id] = m.get(id); m.set(id, 0); } }
            else { bool any = false; for (auto* f : G) { auto id = std::string("mx_") + f + std::to_string(st); if (eqSaved.count(id) && std::abs(eqSaved[id]) > 0.01) { m.set(id, eqSaved[id]); any = true; } }
                   if (!any) { m.set("mx_pkg" + std::to_string(st), 3.0); if (eqg) eqg->selBand = 2; } }
            if (eqg) eqg->repaint(); return;
        }
        std::string p = key == "tun" ? std::string("tn_amt") : Model::stripParam(m.selected, def.key);
        if (p.empty() || m.def(p) == nullptr) { c.showMessage(U(def.name) + juce::String(" is not used on this strip")); return; }
        double v = m.get(p);
        if (v > 0.5) { lastOn[p] = v; m.set(p, 0); }
        else m.set(p, lastOn.count(p) ? lastOn[p] : (key == "gtr" ? 100.0 : 50.0));
    }
    void resizedRow() {
        int w = getWidth(), h = getHeight();
        if (scope) scope->setVisible(false);
        headerR = { 0, 0, w, 32 };
        toggleR = { 0, 4, 46, 24 };
        int bw = 0;
        if (badgePill) { bw = badgePill->getComponentID() == "p:fbk_stop" ? 72 : 64; badgePill->setBounds(w - bw, 2, bw, 30); }
        presetR = { w - (bw ? bw + 10 : 0) - 120, 2, 120, 30 };
        badgeR = { presetR.getX() - 10 - 100, 2, 100, 30 };
        int y = 42, right = w;
        if (!shadowPills.empty()) {          // SHADOW: its twelve voices in two rows on the right
            int pw = juce::jlimit(48, 70, (w / 2) / 6 - 6); int gx = w - 6 * (pw + 5);
            for (int v = 0; v < 12; ++v) shadowPills[(size_t) v]->setBounds(gx + (v % 6) * (pw + 5), y + (v / 6) * 30, pw, 26);
            right = gx - 20;
        }
        if (juce::String(def.key) == "drm") { drumR = { juce::jmax(0, right - 260), y + 6, 260, 40 }; right = drumR.getX() - 20; }
        sayR = {};
        if (!stylePills.empty()) {           // GUITAR: the styles on the header's right, what the style does beside the knobs
            int x0 = toggleR.getRight() + 110, avail = presetR.getX() - 10 - x0;
            int pw = juce::jlimit(40, 84, avail / 8 - 5);
            for (int v = 0; v < 8; ++v) stylePills[(size_t) v]->setBounds(presetR.getX() - 10 - (8 - v) * (pw + 5), 3, pw, 28);
            if (w > 700) { sayR = { right - 230, y + 2, 230, h - y - 4 }; right = sayR.getX() - 16; }
        }
        if (eqg) { eqg->setBounds(0, 38, w, h - 38); return; }
        int n = (int) knobs.size(); if (n == 0) return;
        int ks = juce::jlimit(40, 64, h - y - 21);
        float pitch = juce::jmin((float) (ks + 46), (float) right / (float) n);
        if (pitch < ks + 14) { ks = juce::jmax(36, (int) pitch - 14); }
        for (int j = 0; j < n; ++j) {
            float cx = pitch * (j + 0.5f);
            knobs[(size_t) j]->setBounds((int) (cx - ks / 2), y, ks, ks);
            labels[(size_t) j].r = { (int) (cx - pitch / 2), y + ks + 5, (int) pitch, 14 };
        }
        footR = {};
    }
    void resized() override {
        if (rowMode) { resizedRow(); return; }
        if (scope) scope->setVisible(true);
        int w = getWidth(), h = getHeight(), P = 14;
        if (eqg) eqg->setBounds(P, 50, w - 2 * P, h - 64);
        headerR = { P, 12, w - 2 * P, 30 };
        toggleR = { P, 17, 38, 21 };
        int bw = 0;
        if (badgePill) { bw = badgePill->getComponentID() == "p:fbk_stop" ? 64 : 56; badgePill->setBounds(w - P - bw, 15, bw, 26); }
        badgeR = { w - P - (bw ? bw + 6 : 0) - 96, 15, 96, 26 };
        int y = 50;
        if (!stylePills.empty()) {
            int pw = (w - 2 * P - 3 * 5) / 4;
            for (int v = 0; v < 8; ++v) stylePills[(size_t) v]->setBounds(P + (v % 4) * (pw + 5), y + (v / 4) * 26, pw, 22);
            y += 54;
        }
        if (!shadowPills.empty()) {
            int pw = (w - 2 * P - 5 * 5) / 6;
            for (int v = 0; v < 12; ++v) shadowPills[(size_t) v]->setBounds(P + (v % 6) * (pw + 5), y + (v / 6) * 26, pw, 22);
            y += 54;
        }
        if (juce::String(def.key) == "drm") { drumR = { P, y, w - 2 * P, 34 }; y += 42; }
        int foot = 22, n = (int) knobs.size(), cl = juce::jmax(1, cols()), rows = (n + cl - 1) / cl;
        auto area = juce::Rectangle<int>(P, y, w - 2 * P, h - y - foot - 8);
        int ks = juce::jlimit(36, 74, juce::jmin(area.getHeight() / juce::jmax(1, rows) - 26, area.getWidth() / cl - 18));
        area = area.withSizeKeepingCentre(area.getWidth(), juce::jmin(area.getHeight(), rows * (ks + 56)));
        float cw = area.getWidth() / (float) cl, rh = area.getHeight() / (float) juce::jmax(1, rows);
        for (int j = 0; j < n; ++j) {
            int r = j / cl, cc = j % cl;
            float cx = area.getX() + cw * (cc + 0.5f), cy = area.getY() + rh * (r + 0.5f) - 9;
            knobs[(size_t) j]->setBounds((int) (cx - ks / 2), (int) (cy - ks / 2), ks, ks);
            labels[(size_t) j].r = { (int) (cx - cw / 2), (int) (cy + ks / 2 + 6), (int) cw, 15 };
        }
        if (scope) scope->setBounds(P, h - foot - 6, (w - 2 * P) / 2, foot - 4);
        footR = { P + (w - 2 * P) / 2 + 8, h - foot - 6, (w - 2 * P) / 2 - 8, foot - 4 };
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if (toggleR.expanded(6).contains(e.getPosition())) { toggle(); update(); return; }
        if (!nameR.expanded(4).contains(e.getPosition()) && !(rowMode && presetR.contains(e.getPosition()))) return;
        auto& m = c.model(); juce::String key = def.key;
        juce::PopupMenu menu, del;
        auto names = fxpresets::names(key);
        menu.addSectionHeader(U(def.name) + " - presets");
        for (int i = 0; i < names.size(); ++i) { menu.addItem(100 + i, names[i]); del.addItem(300 + i, names[i]); }
        if (names.isEmpty()) menu.addItem(-1, "(none yet)", false);
        menu.addSeparator();
        menu.addItem(1, U("Save these settings as a preset …"));
        if (!names.isEmpty()) menu.addSubMenu("Delete a preset", del);
        menu.addSeparator();
        menu.addItem(2, "Use these settings for every new song", true, fxpresets::hasDefault(key));
        if (fxpresets::hasDefault(key)) menu.addItem(3, "New songs: back to the factory settings");
        menu.addItem(4, "Factory settings now");
        juce::Component::SafePointer<CardView> sp(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this), [sp, key, names, &m](int r) {
            if (sp == nullptr || r == 0) return;
            if (r >= 100 && r < 300) fxpresets::load(m, key, names[r - 100]);
            else if (r >= 300) fxpresets::remove(key, names[r - 300]);
            else if (r == 2) fxpresets::setDefault(m, key);
            else if (r == 3) fxpresets::clearDefault(key);
            else if (r == 4) fxpresets::factory(m, key.toStdString());
            else if (r == 1) {
                auto* w = new juce::AlertWindow("Save a preset", "A name for these " + juce::String(sp->def.name) + " settings:", juce::MessageBoxIconType::NoIcon);
                w->addTextEditor("name", juce::String(sp->def.name).toLowerCase() + " " + juce::String(names.size() + 1));
                w->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey)); w->addButton("Cancel", 0);
                w->enterModalState(true, juce::ModalCallbackFunction::create([w, key, &m](int ok) {
                    auto n = w->getTextEditorContents("name").trim().substring(0, 40);
                    if (ok == 1 && n.isNotEmpty()) fxpresets::save(m, key, n); }), true);
            }
            if (sp != nullptr) sp->update();
        });
    }
    void paint(juce::Graphics& g) override {
        auto r = getLocalBounds().toFloat();
        std::string key = def.key;
        auto col = Theme::fx(key);
        if (rowMode) { paintRow(g); return; }
        drawPanel(g, r, 16.0f);
        bool on = isOn();
        if (on) { juce::Graphics::ScopedSaveState ss(g); juce::Path clip; clip.addRoundedRectangle(r, 16.0f); g.reduceClipRegion(clip);
                  g.setGradientFill(juce::ColourGradient(col.withAlpha(Theme::lightMode() ? 0.16f : 0.11f), 0, 0, col.withAlpha(0.0f), r.getWidth() * 0.62f, r.getHeight() * 0.5f, true));
                  g.fillRect(r); }
        drawToggle(g, toggleR.toFloat(), on, col);
        auto& m = c.model();
        auto pick = [](double v, int n, const char* const* names) { return juce::String(names[juce::jlimit(0, n - 1, (int) (v / 100.0 * (n - 0.01)))]); };
        static const char* DLY[8] = { "1/16", "1/8T", "1/8", "1/8.", "1/4", "1/4.", "1/2", "1/1" };
        static const char* TRM[6] = { "1/1", "1/2", "1/4", "1/8", "1/8T", "1/16" };
        static const char* REV[6] = { "1/8", "1/4", "1/4.", "1/2", "1/2.", "1/1" };
        static const char* FXB[6] = { "LO-FI", "RING", "FILTER", "STUTTER", "METAL", "OCTAVE" };
        static const char* PTH[3] = { "CIRCLE", "SWING", "WANDER" };
        static const char* STY[8] = { "POP", "FUNK", "HIP-HOP", "HOUSE", "BOSSA", "JAZZ", "REGGAE", "AMBIENT" };
        static const char* KIT[4] = { "ACOUSTIC", "808", "909", "LO-FI" };
        static const char* SCL[2] = { "CHROMATIC", "IN-KEY" };
        static const char* N[12] = { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };
        juce::String badge, foot;
        if (key == "dly") badge = pick(m.get("dly_time"), 8, DLY);
        if (key == "trm") badge = pick(m.get("trm_rate"), 6, TRM);
        if (key == "rev") badge = pick(m.get("rev_time"), 6, REV);
        if (key == "fxb") badge = pick(m.get("fxb_mode"), 6, FXB);
        if (key == "orb") {
            badge = pick(m.get("orb_path"), 3, PTH);
            static const char* DIR[8] = { "FRONT", "FRONT-R", "RIGHT", "BACK-R", "BEHIND", "BACK-L", "LEFT", "FRONT-L" };
            static const char* DIS[4] = { "close", "near", "far", "distant" };
            float pos = c.snap("orb_pos"), dm = c.snap("orb_dm");
            int di = ((int) ((pos + 0.0625f) * 8)) % 8, dd = (dm > 1.2f) + (dm > 3.5f) + (dm > 8.0f);
            foot = juce::String(DIR[juce::jlimit(0, 7, di)]) + U(" · ") + DIS[dd];
        }
        if (key == "tun") { badge = pick(m.get("tn_scale"), 2, SCL); foot = juce::String((int) std::round(c.snap("tn_corr") * 100)) + U("¢"); }
        if (key == "halo") { int k = (int) c.snap("halo_key"); badge = k >= 0 ? juce::String(N[k % 12]) + U(" · ") + N[(k + 9) % 12] + "m" : juce::String(U("KEY –"));
                             foot = juce::String((int) c.snap("halo_n")) + " voices";
                             if (sendKnob) sendKnob->enabled = !(c.model().selected >= 1 && c.model().selected <= 3); }
        if (key == "fbk") { static const char* FM[3] = { "CATCH", "LISTEN", "HOLD" }; static const char* FH[5] = { "the note", "octave", "12th", "2 octaves", "free" };
                            foot = pick(m.get("fbk_mode"), 3, FM) + U(" · ") + pick(m.get("fbk_harm"), 5, FH); }
        if (key == "pdl" && m.get("pdl_auto") > 4) { static const char* AP[4] = { "every 2 bars", "every bar", "every half bar", "every beat" };
                            foot = U("auto · ") + AP[juce::jlimit(0, 3, (int) (m.get("pdl_auto") / 100.0 * 3.99))]; }
        // the header: name ▾ (presets), what it does, its value
        auto f = Theme::font(14.0f, 2);
        juce::String nm = U(def.name);
        int nw = (int) juce::GlyphArrangement::getStringWidth(f, nm) + 4;
        nameR = { toggleR.getRight() + 12, 14, nw + 14, 26 };
        g.setColour(on ? Theme::txt() : Theme::sub()); g.setFont(f); g.drawText(nm, nameR.withWidth(nw), juce::Justification::centredLeft);
        label(g, U("▾"), { nameR.getX() + nw, 14, 12, 26 }, 9.0f, Theme::sub(), 0);
        int bx = badgePill ? badgePill->getX() - 6 : getWidth() - 14;
        if (badge.isNotEmpty()) {
            int bw2 = (int) juce::GlyphArrangement::getStringWidth(Theme::font(8.0f, 2), badge) + 22;
            auto br = juce::Rectangle<int>(bx - bw2, 15, bw2, 26); bx = br.getX() - 6;
            g.setColour(Theme::btn()); g.fillRoundedRectangle(br.toFloat(), 8.0f);
            label(g, badge, br, 8.0f, Theme::sub(), 2, juce::Justification::centred);
        }
        auto descR = juce::Rectangle<int>(nameR.getRight() + 6, 14, bx - nameR.getRight() - 10, 26);
        auto df = Theme::font(9.0f, 0);
        if (descR.getWidth() > juce::GlyphArrangement::getStringWidth(df, U(def.desc)) + 4) label(g, U(def.desc), descR, 9.0f, Theme::sub(), 0);
        if (key == "drm") {
            g.setColour(Theme::scr()); g.fillRoundedRectangle(drumR.toFloat(), 8.0f);
            label(g, pick(m.get("drm_style"), 8, STY), drumR.withWidth(drumR.getWidth() / 2), 10.0f, Theme::txt(), 2, juce::Justification::centred);
            label(g, pick(m.get("drm_kit"), 4, KIT), drumR.withTrimmedLeft(drumR.getWidth() / 2), 10.0f, Theme::txt(), 2, juce::Justification::centred);
        }
        for (auto& l : labels) label(g, l.text, l.r, 9.0f, l.send ? Theme::ink(col) : Theme::sub(), 2, juce::Justification::centred);
        if (foot.isNotEmpty()) label(g, foot, footR, 8.0f, Theme::txt(), 2, juce::Justification::centredRight);
    }
    juce::String badgeText() {
        auto& m = c.model(); std::string key = def.key;
        auto pick = [](double v, int n, const char* const* names) { return juce::String(names[juce::jlimit(0, n - 1, (int) (v / 100.0 * (n - 0.01)))]); };
        static const char* DLY[8] = { "1/16", "1/8T", "1/8", "1/8.", "1/4", "1/4.", "1/2", "1/1" };
        static const char* TRM[6] = { "1/1", "1/2", "1/4", "1/8", "1/8T", "1/16" };
        static const char* REV[6] = { "1/8", "1/4", "1/4.", "1/2", "1/2.", "1/1" };
        static const char* FXB[6] = { "LO-FI", "RING", "FILTER", "STUTTER", "METAL", "OCTAVE" };
        static const char* PTH[3] = { "CIRCLE", "SWING", "WANDER" };
        static const char* SCL[2] = { "CHROMATIC", "IN-KEY" };
        static const char* N[12] = { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };
        if (key == "dly") return pick(m.get("dly_time"), 8, DLY);
        if (key == "trm") return pick(m.get("trm_rate"), 6, TRM);
        if (key == "rev") return pick(m.get("rev_time"), 6, REV);
        if (key == "fxb") return pick(m.get("fxb_mode"), 6, FXB);
        if (key == "orb") return pick(m.get("orb_path"), 3, PTH);
        if (key == "tun") return pick(m.get("tn_scale"), 2, SCL);
        if (key == "halo") { int k = (int) c.snap("halo_key"); return k >= 0 ? juce::String(N[k % 12]) + U(" · ") + N[(k + 9) % 12] + "m" : juce::String(U("KEY –")); }
        return {};
    }
    void paintRow(juce::Graphics& g) {
        std::string key = def.key; auto col = Theme::fx(key); auto& m = c.model();
        bool on = isOn();
        drawSoftShades(g, *this);
        drawToggle(g, toggleR.toFloat(), on, col);
        auto f = Theme::font(16.0f, 2); juce::String nm = U(def.name);
        nm = nm.length() <= 3 ? nm : niceName(nm);
        int nw = (int) juce::GlyphArrangement::getStringWidth(f, nm) + 4;
        nameR = { toggleR.getRight() + 16, 2, nw, 30 };
        g.setColour(on ? Theme::txt() : Theme::txt().withAlpha(0.7f)); g.setFont(f); g.drawText(nm, nameR, juce::Justification::centredLeft);
        auto descR = juce::Rectangle<int>(nameR.getRight() + 14, 2, badgeR.getX() - nameR.getRight() - 20, 30);
        auto df = Theme::softUI() ? Theme::mono(8.5f) : Theme::font(9.0f, 0);
        juce::String ds = U(def.desc); if (Theme::softUI()) ds = ds.toUpperCase();
        if (!stylePills.empty()) descR.setRight(stylePills.front()->getX() - 10);
        if (descR.getWidth() > juce::GlyphArrangement::getStringWidth(df, ds) + 4) { g.setColour(Theme::sub()); g.setFont(df); g.drawText(ds, descR, juce::Justification::centredLeft); }
        if (!sayR.isEmpty()) {
            int v = juce::jlimit(0, 7, (int) std::lround(m.get("gtr_style")));
            label(g, juce::String(GTR_STYLE[v]).toUpperCase(), sayR.withHeight(18), 9.5f, Theme::txt(), 2);
            g.setColour(Theme::sub()); g.setFont(Theme::font(9.5f, 0));
            g.drawFittedText(U(GTR_SAYS[v]) + (m.get("gtr_oct") > 1 ? U(" · OCTAVE: up to the guitar's range") : juce::String()),
                             sayR.withTrimmedTop(20).withHeight(54), juce::Justification::topLeft, 3, 1.0f);
        }
        auto bt = badgeText();
        if (bt.isNotEmpty()) mlabel(g, bt, badgeR, 8.5f, Theme::sub(), juce::Justification::centredRight);
        // presets
        auto pr = presetR.toFloat().reduced(2.0f);
        if (Theme::softUI()) softRaised(g, pr, pr.getHeight() * 0.5f, 3.0f, Theme::btn()); else { g.setColour(Theme::btn()); g.fillRoundedRectangle(pr, pr.getHeight() * 0.5f); }
        label(g, U("Presets ▾"), presetR, 10.5f, Theme::txt(), 1, juce::Justification::centred);
        if (key == "drm") {
            static const char* STY[8] = { "POP", "FUNK", "HIP-HOP", "HOUSE", "BOSSA", "JAZZ", "REGGAE", "AMBIENT" };
            static const char* KIT[4] = { "ACOUSTIC", "808", "909", "LO-FI" };
            auto pick = [](double v, int n, const char* const* names) { return juce::String(names[juce::jlimit(0, n - 1, (int) (v / 100.0 * (n - 0.01)))]); };
            if (Theme::softUI()) softWell(g, drumR.toFloat(), 12.0f); else { g.setColour(Theme::scr()); g.fillRoundedRectangle(drumR.toFloat(), 8.0f); }
            label(g, pick(m.get("drm_style"), 8, STY), drumR.withWidth(drumR.getWidth() / 2), 10.0f, Theme::txt(), 2, juce::Justification::centred);
            label(g, pick(m.get("drm_kit"), 4, KIT), drumR.withTrimmedLeft(drumR.getWidth() / 2), 10.0f, Theme::txt(), 2, juce::Justification::centred);
        }
        for (auto& l : labels) mlabel(g, l.text, l.r, 8.0f, l.send ? Theme::ink(col) : Theme::sub(), juce::Justification::centred);
    }
    void paintOverChildren(juce::Graphics& g) override {      // switched off: the knobs a little quieter
        if (rowMode) return;
        if (isOn() || juce::String(def.key) == "drm") return;
        g.setColour(Theme::cardS().withAlpha(0.32f)); for (auto* k : knobs) g.fillEllipse(k->getBounds().toFloat());
    }
private:
    Canvas& c; const CardDef& def;
    juce::OwnedArray<juce::Component> kids;
    struct L { juce::String text; juce::Rectangle<int> r; bool send; };
    std::vector<L> labels;
    std::vector<Knob*> knobs; std::vector<Pill*> shadowPills, stylePills;
    juce::Rectangle<int> sayR;
    Knob* sendKnob = nullptr; Pill* badgePill = nullptr; MiniScope* scope = nullptr; EqGraph* eqg = nullptr;
    std::map<std::string, double> eqSaved;     // BAND EQ switched off: what it was
    juce::Rectangle<int> headerR, toggleR, nameR, badgeR, drumR, footR, presetR;
    std::map<std::string, double> lastOn;
};

// ===================================================================== 1.6: the effect map
// every shown effect, grouped in its family; lit = working now. Tap a family (or an effect) to open it below.
class FxMap : public juce::Component {
public:
    explicit FxMap(Canvas& cv) : c(cv) {}
    bool compact = false;      // 2.1: inside the effects panel - families on top, the effects below, no panel of its own
    SoftSpring famGlide;       // 2.3: the raised capsule slides to the open family
    struct Hit { juce::Rectangle<int> r; int fam = -1, card = -1, act = 0; };   // act: 1 choose, 2 prev page, 3 next page, 4 the rest
    std::vector<Hit> hits;
    std::vector<int> overflow;                // the open family's effects that have no key of their own (in "+N ▾")
    void paint(juce::Graphics& g) override {
        // 2.1: one clean row - the six families as tabs, then the open family's effects as keys with room between them
        hits.clear();
        auto b = getLocalBounds();
        if (!compact) drawPanel(g, b.toFloat(), 16.0f);
        const bool two = getHeight() > 90, soft = Theme::softUI();
        auto in = compact ? b : b.reduced(14, 9);
        auto& ct = cardTable();
        auto key = [&](juce::Rectangle<int> r, bool pressed) {
            auto rf = r.toFloat(); float rr = rf.getHeight() * 0.5f;
            if (soft) { if (pressed) softWell(g, rf, rr); else softRaised(g, rf, rr, 3.0f, Theme::btn()); }
            else { g.setColour(pressed ? Theme::sel() : Theme::btn()); g.fillRoundedRectangle(rf, rr); } };
        const int rowH = two ? (in.getHeight() - 8) / 2 : in.getHeight(), kh = juce::jmin(34, rowH);
        auto first = in.removeFromTop(rowH); if (two) in.removeFromTop(8);
        auto fnt = [](float sz) { return Theme::font(sz, 1); };
        // right: choose effects, the pages
        juce::String cht = U(compact ? "+ Choose" : "+  Choose effects");
        int chW = (int) juce::GlyphArrangement::getStringWidth(fnt(10.5f), cht) + 34;
        juce::Rectangle<int> ch;
        if (compact) { in.removeFromRight(12); ch = in.removeFromRight(chW).withSizeKeepingCentre(chW, kh); in.removeFromRight(10); }   // (room for its shade: not cut at the edge)
        else { ch = first.removeFromRight(chW).withSizeKeepingCentre(chW, kh); first.removeFromRight(12); }
        key(ch, false); label(g, cht, ch, 10.5f, Theme::txt(), 1, juce::Justification::centred);
        hits.push_back({ ch, -1, -1, 1 });
        if (c.numCardPages > 1 && !compact) {
            auto pg = first.removeFromRight(118); first.removeFromRight(10);
            auto l = pg.removeFromLeft(kh).withSizeKeepingCentre(kh, kh), r = pg.removeFromRight(kh).withSizeKeepingCentre(kh, kh);
            key(l, false); key(r, false);
            label(g, U("‹"), l, 15.0f, c.cardPage > 0 ? Theme::txt() : Theme::off(), 2, juce::Justification::centred);
            label(g, U("›"), r, 15.0f, c.cardPage < c.numCardPages - 1 ? Theme::txt() : Theme::off(), 2, juce::Justification::centred);
            label(g, juce::String(c.cardPage + 1) + " / " + juce::String(c.numCardPages), pg, 10.5f, Theme::txt(), 1, juce::Justification::centred);
            hits.push_back({ l, -1, -1, 2 }); hits.push_back({ r, -1, -1, 3 });
        }
        // the families
        static const char* FN[Canvas::NFAM] = { "Tone", "Movement", "Space", "Echoes", "Texture", "Rhythm" };
        float tfs = 10.5f; int tabPad = 30;
        auto tabW = [&](int f) { return (int) juce::GlyphArrangement::getStringWidth(fnt(tfs), FN[f]) + tabPad; };
        int tabsTotal = 0; for (int f = 0; f < Canvas::NFAM; ++f) tabsTotal += tabW(f);
        int maxTabs = two ? first.getWidth() : first.getWidth() / 2;
        if (compact) tabPad = 26;
        while (tabsTotal + 8 > maxTabs && tfs > 8.5f) { tfs -= 0.5f; tabPad = juce::jmax(18, tabPad - 2); tabsTotal = 0; for (int f = 0; f < Canvas::NFAM; ++f) tabsTotal += tabW(f); }
        if (compact && two) { int extra = (first.getWidth() - 8 - tabsTotal) / Canvas::NFAM; if (extra > 0) { tabPad += juce::jmin(extra, 30); tabsTotal = 0; for (int f = 0; f < Canvas::NFAM; ++f) tabsTotal += tabW(f); } }
        auto well = first.removeFromLeft(tabsTotal + 8).withSizeKeepingCentre(tabsTotal + 8, kh + 6);
        if (soft) softWell(g, well.toFloat(), well.getHeight() * 0.5f); else { g.setColour(Theme::scr()); g.fillRoundedRectangle(well.toFloat(), well.getHeight() * 0.5f); }
        int tx = well.getX() + 4;
        std::vector<juce::Rectangle<int>> trs;
        for (int f = 0; f < Canvas::NFAM; ++f) { int w = tabW(f); trs.push_back({ tx, well.getY() + 3, w, well.getHeight() - 6 }); tx += w; }
        if (soft) {                // the capsule glides between the families
            famGlide.slide = true; famGlide.onMove = [this] { repaint(); }; famGlide.to((float) c.fxFamily);
            float gv = juce::jlimit(0.0f, (float) Canvas::NFAM - 1.0f, famGlide.v); int a = (int) std::floor(gv), b2 = juce::jmin(Canvas::NFAM - 1, a + 1); float t = gv - a;
            auto ra = trs[(size_t) a].toFloat(), rb = trs[(size_t) b2].toFloat();
            juce::Rectangle<float> cr(ra.getX() + (rb.getX() - ra.getX()) * t, ra.getY(), ra.getWidth() + (rb.getWidth() - ra.getWidth()) * t, ra.getHeight());
            float sp = std::abs(famGlide.vel); cr = cr.withSizeKeepingCentre(cr.getWidth() * (1.0f + juce::jmin(0.2f, sp * 0.6f)), cr.getHeight() * (1.0f - juce::jmin(0.1f, sp * 0.3f)));
            softRaised(g, cr, cr.getHeight() * 0.5f, 3.0f, Theme::btn());
        }
        for (int f = 0; f < Canvas::NFAM; ++f) {
            auto tr = trs[(size_t) f];
            bool open = f == c.fxFamily; int on = 0; auto fc = c.familyCards(f);
            for (int i : fc) on += c.fxUsed(ct[(size_t) i].key);
            if (open && !soft) key(tr, false);
            auto tf = fnt(tfs); float tw2 = juce::GlyphArrangement::getStringWidth(tf, FN[f]);
            float x0 = tr.getCentreX() - tw2 * 0.5f + (on ? 4.0f : 0.0f);
            if (on) softLed(g, { x0 - 9.0f, (float) tr.getCentreY() }, 2.4f, Canvas::familyColour(f), true);
            g.setColour(open ? Theme::txt() : Theme::sub()); g.setFont(tf);
            g.drawText(FN[f], juce::Rectangle<float>(x0, (float) tr.getY(), tw2 + 4, (float) tr.getHeight()), juce::Justification::centredLeft);
            hits.push_back({ tr, f, -1, 0 });
        }
        // the open family's effects
        auto area = two ? in : first.withTrimmedLeft(16);
        auto fc = c.familyCards(c.fxFamily);
        auto col = Canvas::familyColour(c.fxFamily);
        if (fc.isEmpty()) { label(g, "none chosen - tap  + Choose effects", area, 10.0f, Theme::sub(), 1); return; }
        float cfs = 10.5f; int gap = 8;
        auto nmOf = [&](int ci) { juce::String n = U(ct[(size_t) ci].name); return n.length() <= 3 ? n : niceName(n); };
        auto chipW = [&](int ci) { return (int) juce::GlyphArrangement::getStringWidth(fnt(cfs), nmOf(ci)) + 40; };
        auto totalW = [&] { int t = 0; for (int ci : fc) t += chipW(ci) + gap; return t - gap; };
        while (totalW() > area.getWidth() && cfs > 9.5f) { cfs -= 0.5f; gap = juce::jmax(6, gap - 1); }
        // 2.7: when they don't all fit, the open one is always among the keys, and "+N" opens a list of the rest (each one usable)
        {
            int fit = 0, xx = area.getX(); const int moreW = 64;
            for (int k = 0; k < fc.size(); ++k) { int w = chipW(fc[k]); bool last = k == fc.size() - 1;
                if (xx + w > area.getRight() - (last ? 0 : moreW + gap)) break; xx += w + gap; ++fit; }
            if (fit < fc.size()) {
                int open = -1; for (int k = 0; k < fc.size(); ++k) if (c.focusFx() == juce::String(ct[(size_t) fc[k]].key)) open = k;
                if (open >= fit && fit > 0) { int v = fc[open]; fc.remove(open); fc.insert(fit - 1, v); }
            }
            overflow.clear(); for (int k = fit; k < fc.size(); ++k) overflow.push_back(fc[k]);
        }
        int x = area.getX();
        for (int k = 0; k < fc.size(); ++k) {
            int ci = fc[k]; int w = chipW(ci);
            if (k >= fc.size() - (int) overflow.size()) {     // no room: one more key opens the rest
                juce::Rectangle<int> mr(x, area.getCentreY() - kh / 2, juce::jmin(64, juce::jmax(40, area.getRight() - x)), kh);
                bool anyOn = false; for (int oc : overflow) anyOn = anyOn || c.fxUsed(ct[(size_t) oc].key);
                key(mr, false);
                if (anyOn) softLed(g, { (float) mr.getX() + 14.0f, (float) mr.getCentreY() }, 2.6f, col, true);
                label(g, U("+") + juce::String((int) overflow.size()) + U(" ▾"), mr.withTrimmedLeft(anyOn ? 10 : 0), 10.0f, Theme::txt(), 1, juce::Justification::centred);
                hits.push_back({ mr, c.fxFamily, -1, 4 });
                break;
            }
            juce::Rectangle<int> r(x, area.getCentreY() - kh / 2, w, kh); x += w + gap;
            bool u = c.fxUsed(ct[(size_t) ci].key), shown = compact && c.focusFx() == juce::String(ct[(size_t) ci].key);
            key(r, u || shown);
            auto tf = fnt(cfs); float tw2 = juce::GlyphArrangement::getStringWidth(tf, nmOf(ci));
            float x0 = r.getCentreX() - tw2 * 0.5f + 5.0f;
            softLed(g, { x0 - 10.0f, (float) r.getCentreY() }, 2.6f, col, u);
            g.setColour(u || shown ? Theme::txt() : Theme::txt().withAlpha(0.75f)); g.setFont(tf);
            g.drawText(nmOf(ci), juce::Rectangle<float>(x0, (float) r.getY(), tw2 + 4, (float) r.getHeight()), juce::Justification::centredLeft);
            hits.push_back({ r, c.fxFamily, ci, 0 });
        }
    }
    void mouseUp(const juce::MouseEvent& e) override {
        auto pt = e.getPosition();
        for (auto it = hits.rbegin(); it != hits.rend(); ++it) if (it->r.contains(pt)) {
            if (it->act == 1) c.openLook(true);
            else if (it->act == 2) { if (c.cardPage > 0) { --c.cardPage; c.layoutCards(); } }
            else if (it->act == 3) { if (c.cardPage < c.numCardPages - 1) { ++c.cardPage; c.layoutCards(); } }
            else if (it->act == 4) {          // the effects that did not fit: a list, each one opens
                auto& ct = cardTable(); juce::PopupMenu m;
                m.addSectionHeader("MORE EFFECTS");
                for (int ci : overflow) m.addItem(1 + ci, niceName(U(ct[(size_t) ci].name)), true, c.fxUsed(ct[(size_t) ci].key));
                m.addSeparator(); m.addItem(9999, U("+ Choose effects …"));
                juce::Component::SafePointer<FxMap> sp(this); auto rr = it->r;
                m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(localAreaToGlobal(rr)), [sp](int r) {
                    if (sp == nullptr || r <= 0) return;
                    if (r == 9999) sp->c.openLook(true); else sp->c.showCard(r - 1);
                    sp->repaint(); });
            }
            else if (it->card >= 0) c.showCard(it->card);
            else if (it->fam >= 0) c.showFamily(it->fam);
            repaint(); return;
        }
    }
private:
    Canvas& c;
};

int Canvas::familyOf(const juce::String& k) {
    static const std::map<juce::String, int> F = {
        { "eq", 0 }, { "beq", 0 }, { "drv", 0 }, { "gtr", 0 }, { "swl", 0 }, { "tun", 0 }, { "wah", 0 }, { "flt", 0 }, { "oct", 0 }, { "pit", 0 }, { "crs", 0 }, { "tap", 0 }, { "pdl", 0 },
        { "trm", 1 }, { "phs", 1 }, { "cho", 1 }, { "flg", 1 }, { "vib", 1 }, { "rng", 1 },
        { "spc", 2 }, { "orb", 2 }, { "spr", 2 },
        { "dly", 3 }, { "rev", 3 }, { "fxb", 3 }, { "shd", 3 }, { "png", 3 }, { "stu", 3 },
        { "halo", 4 }, { "res", 4 }, { "grn", 4 }, { "frz", 4 }, { "fbk", 4 }, { "voc", 4 }, { "tlk", 4 },
        { "drm", 5 } };
    auto it = F.find(k); return it == F.end() ? 4 : it->second;
}
const char* Canvas::familyName(int f) { static const char* N[NFAM] = { "TONE", "MOVEMENT", "SPACE", "ECHOES", "TEXTURE", "RHYTHM" }; return N[juce::jlimit(0, NFAM - 1, f)]; }
juce::Colour Canvas::familyColour(int f) { static const char* K[NFAM] = { "eq", "trm", "spc", "dly", "halo", "drv" }; return Theme::fx(K[juce::jlimit(0, NFAM - 1, f)]); }
juce::Array<int> Canvas::familyCards(int f) const {
    juce::Array<int> v; auto& ct = cardTable();
    for (int i = 0; i < (int) ct.size(); ++i) if (host.visibleCards.contains(ct[(size_t) i].key) && familyOf(ct[(size_t) i].key) == f) v.add(i);
    return v;
}
bool Canvas::fxUsed(const juce::String& key) {
    static const std::map<juce::String, int> bit = { { "eq", 0 }, { "drv", 1 }, { "trm", 2 }, { "phs", 3 }, { "swl", 4 }, { "cho", 5 }, { "dly", 6 },
        { "rev", 7 }, { "fxb", 8 }, { "shd", 9 }, { "orb", 10 }, { "res", 12 }, { "grn", 13 }, { "frz", 14 }, { "spc", 15 } };
    if (key == "halo") return snap("halo_used") > 0.5f;
    if (key == "tun") return model().get("tn_amt") > 0;
    if (key == "drm") return model().get("drm_on") > 0.5;
    if (key == "beq") { for (int s = 0; s < NSTRIP; ++s) { auto k = [&](const char* f) { return model().get(std::string("mx_") + f + std::to_string(s)); };
        if (k("hp") > 0 || std::abs(k("lsg")) > 0.01 || std::abs(k("pkg")) > 0.01 || std::abs(k("p2g")) > 0.01 || std::abs(k("hsg")) > 0.01) return true; } return false; }
    auto it = bit.find(key);
    if (it != bit.end()) return (((int) snap("fxused")) >> it->second) & 1;
    for (int s = 0; s < NSTRIP; ++s) { auto id = Model::stripParam(s, key.toStdString()); if (model().def(id) != nullptr && model().get(id) > 0.5) return true; }
    return false;
}
// 2.1: the effect the strips' SEND knobs work on: the first one open below
juce::String Canvas::focusFx() const {
    for (auto* cv : cards) if (cv->isVisible()) return juce::String(cv->key());
    auto fc = familyCards(fxFamily); return fc.isEmpty() ? juce::String() : juce::String(cardTable()[(size_t) fc[0]].key);
}
void Canvas::showFamily(int f, int page) { if (f != fxFamily) fxCard = -1; fxFamily = juce::jlimit(0, NFAM - 1, f); cardPage = page; layoutCards(); if (fxMap) fxMap->repaint(); }
void Canvas::showCard(int ci) {
    if (Theme::softUI()) { fxFamily = familyOf(cardTable()[(size_t) ci].key); fxCard = ci; layoutCards(); if (fxMap) fxMap->repaint(); return; }
    int f = familyOf(cardTable()[(size_t) ci].key);
    fxFamily = f; cardPage = 0; layoutCards();                     // learns how many fit on a page
    int idx = familyCards(f).indexOf(ci), per = juce::jmax(1, cardsPerPage);
    showFamily(f, idx < 0 ? 0 : idx / per);
}

// ===================================================================== the canvas
Canvas::Canvas(AudioHost& h) : host(h) {
    setOpaque(true);
    getProperties().set("softShades", true);
    buildTopBar();
    buildScenes();
    for (int s = 0; s < NSTRIP; ++s) { auto* sv = strips.add(new StripView(*this, s)); addAndMakeVisible(sv); }
    masterView = std::make_unique<MasterView>(*this); addAndMakeVisible(masterView.get());
    auto& ct = cardTable();
    for (int i = 0; i < (int) ct.size(); ++i) {
        auto* cv = cards.add(new CardView(*this, ct[(size_t) i]));
        addChildComponent(cv);
    }
    fxMap = std::make_unique<FxMap>(*this); addAndMakeVisible(fxMap.get());
    setup = std::make_unique<SetupPanel>(*this);
    addChildComponent(setup.get()); setup->setBounds(0, 0, 1440, 880);
    look = std::make_unique<LookPanel>(*this);
    addChildComponent(look.get()); look->setBounds(0, 0, 1440, 880);
    spatial = std::make_unique<SpatialPanel>(*this);
    addChildComponent(spatial.get()); spatial->setBounds(0, 0, 1440, 880);
    keyboardWin = std::make_unique<KeyboardPanel>(*this);
    addChildComponent(keyboardWin.get()); keyboardWin->setBounds(0, 0, 1440, 880);
    modularWin = std::make_unique<ModularPanel>(*this);
    addChildComponent(modularWin.get()); modularWin->setBounds(0, 0, 1440, 880);
    exportSheet = std::make_unique<ExportSheet>(*this); addChildComponent(exportSheet.get()); exportSheet->setBounds(0, 0, 1440, 880);
    helpSheet = std::make_unique<HelpSheet>(*this); addChildComponent(helpSheet.get()); helpSheet->setBounds(0, 0, 1440, 880);
    aboutSheet = std::make_unique<AboutSheet>(*this); addChildComponent(aboutSheet.get()); aboutSheet->setBounds(0, 0, 1440, 880);
    importSheet = std::make_unique<ImportSheet>(*this); addChildComponent(importSheet.get()); importSheet->setBounds(0, 0, 1440, 880);
    autoMixSheet = std::make_unique<AutoMixSheet>(*this); addChildComponent(autoMixSheet.get()); autoMixSheet->setBounds(0, 0, 1440, 880);
    menu = std::make_unique<AppMenu>(*this);
    synthWin = std::make_unique<SynthPanel>(*this);
    addChildComponent(synthWin.get()); synthWin->setBounds(0, 0, 1440, 880);
    learnLayer = std::make_unique<LearnOverlay>(*this, host);
    addChildComponent(learnLayer.get()); learnLayer->setBounds(0, 0, 1440, 880);
    learnLayer->onDone = [this] { setMidiLearn(false); };
    learnLayer->activeWindow = [this]() -> juce::Component* { auto* w = topWindow(); return w != nullptr ? w : this; };
    host.onMidiControl = [this](const juce::String& id, int t, int v, bool press) { if (auto* w = learn::find(this, id)) learn::apply(w, t, v, press); };
    host.onLearned = [this] { if (learnLayer->isVisible()) learnLayer->learned(); };
    setWantsKeyboardFocus(true);
    host.onAction = [this](int a) { const char* W[4] = { "REC", U("PLAY / STOP").toRawUTF8(), "UNDO", "NEXT SCENE" };
        flash = a == 1 ? U("PLAY / STOP") : juce::String(W[a]); flashUntil = juce::Time::getMillisecondCounterHiRes() + 900; };
    layoutHeader();
    layoutStrips();
    layoutCards();
    startTimerHz(30);
}

Canvas::~Canvas() { stopTimer(); masterView = nullptr; studioWindow = nullptr; host.onAction = nullptr; host.onMidiControl = nullptr; host.onLearned = nullptr; }

void Canvas::chooseFile(const juce::String& title, const juce::String& pattern, bool save, std::function<void(juce::File)> done, bool dirs) {
   #if JUCE_IOS
    // iPad / iPhone: songs and recordings live in ARCO's folder (Files app → On My iPad → ARCO); the picker only imports audio files
    juce::ignoreUnused(save, dirs);
    chooser = std::make_unique<juce::FileChooser>(title, juce::File(), pattern);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [done](const juce::FileChooser& fc) {
        auto url = fc.getURLResult();
        if (url.isEmpty()) return;
        auto tmp = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(url.getFileName());
        tmp.deleteFile();
        if (auto in = url.createInputStream(juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress))) {
            juce::FileOutputStream os(tmp);
            if (os.openedOk()) { os.writeFromInputStream(*in, -1); os.flush(); }
        }
        if (tmp.existsAsFile()) done(tmp); });
   #else
    chooser = std::make_unique<juce::FileChooser>(title, juce::File::getSpecialLocation(juce::File::userMusicDirectory), pattern);
    int flags = save ? (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting) : juce::FileBrowserComponent::openMode;
    flags |= dirs ? juce::FileBrowserComponent::canSelectDirectories : juce::FileBrowserComponent::canSelectFiles;
    if (dirs && !save) flags |= juce::FileBrowserComponent::canSelectFiles;
    chooser->launchAsync(flags, [done](const juce::FileChooser& fc) { auto f = fc.getResult(); if (f != juce::File()) done(f); });
   #endif
}

juce::File Canvas::songsDir() {
   #if JUCE_IOS
    auto d = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("ARCO Songs");
   #else
    auto d = juce::File::getSpecialLocation(juce::File::userMusicDirectory).getChildFile("ARCO Songs");
   #endif
    d.createDirectory(); return d;
}

void Canvas::doOpen() {
   #if JUCE_IOS
    juce::PopupMenu pm; juce::Array<juce::File> songs;
    for (auto& f : songsDir().findChildFiles(juce::File::findDirectories, false)) if (!f.findChildFiles(juce::File::findFiles, false, "*-settings.json").isEmpty()) songs.add(f);
    if (songs.isEmpty()) { showMessage("no songs saved yet"); return; }
    for (int i = 0; i < songs.size(); ++i) pm.addItem(i + 1, songs[i].getFileName());
    pm.showMenuAsync(juce::PopupMenu::Options(), [this, songs](int r) { if (r > 0) host.openSong(songs[r - 1]); });
   #else
    chooseFile("Open a song (its folder, or its -settings.json)", "*-settings.json", false, [this](juce::File f) { host.openSong(f); }, true);
   #endif
}

void Canvas::doRecShow() {
    if (host.isRecording()) { host.stopRecording(); return; }
   #if JUCE_IOS
    auto d = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("ARCO Recordings"); d.createDirectory();
    host.startRecording(d.getChildFile("show " + juce::Time::getCurrentTime().formatted("%Y-%m-%d %H-%M") + ".wav"));
   #else
    chooseFile("Record the show to", "*.wav", true, [this](juce::File f) { host.startRecording(f.withFileExtension("wav")); });
   #endif
}

// ===================================================================== 1.6: the top bar and the scene row
// groups: 0 ARCO  1 transport  2 tempo  3 song  4 power  5 scenes  6 tracks  7 windows  8 the flash word
static const int GW[9] = { 132, 400, 530, 266, 48, 385, 250, 684, 150 };
void Canvas::layoutHeader() {
    const int topH = 60, navH = 44;
    if (inShell) {          // 2.0: only the scene row (scenes, tracks, the window buttons left) - the rest is in the shell's bar
        for (auto& k : hk) k.c->setVisible(k.grp >= 5);
        for (auto* b : winBtns) { auto id = b->getComponentID(); b->setVisible(id != "t:synth" && id != "t:keys" && id != "t:studio" && id != "t:setup"); }
        int nb = 0; for (auto* b : winBtns) nb += b->isVisible();
        int ww = juce::jmin(GW[7], 120 * nb + 10);
        if (!portrait) { grpR[5] = { 18, 10, GW[5], navH }; grpR[6] = { 411, 10, GW[6], navH }; grpR[8] = { 669, 10, GW[8], navH }; grpR[7] = { W - 16 - ww, 10, ww, navH }; headerBottom = 62; }
        else { grpR[5] = { 18, 10, GW[5], navH }; grpR[6] = { 411, 10, GW[6], navH }; grpR[8] = { 669, 10, juce::jmin(GW[8], W - 16 - 669), navH }; grpR[7] = { 18, 62, W - 34, navH }; headerBottom = 114; }
        for (int k = 0; k <= 4; ++k) grpR[k] = {};
        for (auto& k : hk) if (k.grp >= 5) k.c->setBounds(k.rel.translated(grpR[k.grp].getX(), grpR[k.grp].getY()));
        const bool soft = Theme::softUI();
        for (auto& k : hk) { auto id = k.c->getComponentID(); if (id == "t:ntr-" || id == "t:ntr+") k.c->setVisible(soft); }
        if (soft) {           // as the design: A B C D with little lights in one strip; tracks - 4 +; send
            grpR[5] = { 26, 12, 4 * 78 + 10, navH - 4 }; grpR[6] = { grpR[5].getRight() + 14, 12, 330, navH - 4 };
            for (auto& k : hk) {
                auto id = k.c->getComponentID(); auto g5 = grpR[5], g6 = grpR[6];
                if (id.startsWith("scene")) { int i = id.getTrailingIntValue() - 1; k.c->setBounds(g5.getX() + 5 + i * 78, g5.getY() + 3, 50, g5.getHeight() - 6); }
                else if (id.startsWith("cue")) { int i = id.getTrailingIntValue() - 1; k.c->setBounds(g5.getX() + 55 + i * 78, g5.getY() + 6, 24, g5.getHeight() - 12); }
                else if (id == "t:ntr-") k.c->setBounds(g6.getX() + 80, g6.getY() + 5, 30, g6.getHeight() - 10);
                else if (id == "t:ntr") k.c->setBounds(g6.getX() + 112, g6.getY() + 4, 34, g6.getHeight() - 8);
                else if (id == "t:ntr+") k.c->setBounds(g6.getX() + 148, g6.getY() + 5, 30, g6.getHeight() - 10);
            }
        }
        std::vector<juce::Component*> vis; for (auto* b : winBtns) if (b->isVisible()) vis.push_back(b);
        int n = (int) vis.size(), pad = 5, gap = 3;
        float bw = (grpR[7].getWidth() - 2 * pad - (n - 1) * gap) / (float) juce::jmax(1, n);
        for (int i = 0; i < n; ++i) vis[(size_t) i]->setBounds(grpR[7].getX() + pad + (int) (i * (bw + gap)), grpR[7].getY() + pad, (int) bw, navH - 2 * pad);
        return;
    }
    if (!portrait) {
        grpR[0] = { 18, 8, GW[0], topH }; grpR[1] = { 156, 8, GW[1], topH }; grpR[2] = { 564, 8, GW[2], topH };
        grpR[3] = { W - 16 - 48 - 8 - GW[3], 8, GW[3], topH }; grpR[4] = { W - 16 - 48, 8, 48, topH };
        grpR[5] = { 18, 78, GW[5], navH }; grpR[6] = { 411, 78, GW[6], navH };
        grpR[7] = { W - 16 - GW[7], 78, GW[7], navH }; grpR[8] = { 669, 78, GW[8], navH };
        headerBottom = 130;
    } else {
        grpR[0] = { 18, 8, GW[0], topH }; grpR[1] = { 156, 8, GW[1], topH }; grpR[4] = { W - 16 - 48, 8, 48, topH };
        grpR[2] = { 18, 76, GW[2], topH }; grpR[3] = { 556, 76, juce::jmin(GW[3], W - 16 - 556), topH };
        grpR[5] = { 18, 144, GW[5], navH }; grpR[6] = { 411, 144, GW[6], navH }; grpR[8] = { 669, 144, juce::jmin(GW[8], W - 16 - 669), navH };
        grpR[7] = { 18, 196, W - 34, navH };
        headerBottom = 248;
    }
    for (auto& k : hk) k.c->setBounds(k.rel.translated(grpR[k.grp].getX(), grpR[k.grp].getY()));
    int n = (int) winBtns.size(), pad = 5, gap = 3;
    float bw = (grpR[7].getWidth() - 2 * pad - (n - 1) * gap) / (float) juce::jmax(1, n);
    for (int i = 0; i < n; ++i) winBtns[(size_t) i]->setBounds(grpR[7].getX() + pad + (int) (i * (bw + gap)), grpR[7].getY() + pad, (int) bw, navH - 2 * pad);
}

void Canvas::setLayout(bool tall, int w, int h) {
    if (tall == portrait && w == W && h == H) return;
    portrait = tall; W = w; H = h;
    layoutHeader();
    // the full-screen windows (SETUP, SYNTH, the sheets ...) keep their design, scaled to the width
    float s = (float) W / 1440.0f;
    auto fit = [&](juce::Component* c) { if (c == nullptr) return;
        c->setBounds(0, 0, 1440, portrait ? (int) std::ceil(H / s) : 880);              // the whole screen is dimmed behind it
        c->setTransform(portrait ? juce::AffineTransform::scale(s).translated(0.0f, 60.0f) : juce::AffineTransform());
        if (!portrait && H < 880) {        // (in the shell the station is a little shorter: the window shrinks to fit, centred)
            float k = juce::jmin(H / 880.0f, W / 1440.0f); c->setTransform(juce::AffineTransform::scale(k).translated((W - 1440 * k) * 0.5f, 0.0f)); } };
    for (juce::Component* c : { (juce::Component*) setup.get(), (juce::Component*) look.get(), (juce::Component*) exportSheet.get(), (juce::Component*) helpSheet.get(),
                                (juce::Component*) aboutSheet.get(), (juce::Component*) importSheet.get(), (juce::Component*) autoMixSheet.get(), (juce::Component*) synthWin.get(), (juce::Component*) spatial.get(),
                                (juce::Component*) keyboardWin.get(), (juce::Component*) modularWin.get() }) fit(c);
    if (learnLayer) learnLayer->setBounds(0, 0, W, H);
   #if JUCE_IOS
    if (studioView != nullptr) studioView->setBounds(0, 0, W, H);          // STUDIO uses the whole screen either way
   #endif
    layoutStrips();
    layoutCards();
    repaint();
}

void Canvas::buildTopBar() {
    auto& m = model();
    // the ARCO title opens the menus (File, Edit, View, Help) - on the Mac they are also in the menu bar
    auto* mb = hadd<Pill>(0, { 0, 0, 120, 30 }, "", [] { return juce::Colours::transparentBlack; }, 8.0f, 6.0f);
    mb->onClick = [this] { showMenu(); };
    // transport
    auto* play = hadd<Pill>(1, { 6, 6, 72, 48 }, "", [this] { int t = (int) snap("transport"); return t == 2 ? Theme::amber() : Theme::green(); }, 15.0f, 12.0f);
    play->icon = 1; play->tint = true; play->onFn = [] { return true; };
    play->solidFn = [this] { int t = (int) snap("transport"); return t == 1 || t == 2; };
    play->onClick = [this] { model().press("st_looper", "playall"); }; play->setComponentID("t:play");
    auto* stop = hadd<Pill>(1, { 84, 6, 54, 48 }, "", [] { return Theme::btn(); }, 13.0f, 12.0f);
    stop->icon = 2; stop->textColour = [] { return Theme::txt(); };
    stop->onClick = [this] { model().press("st_looper", "stopall"); }; stop->setComponentID("t:stop");
    auto* undo = hadd<Pill>(1, { 144, 6, 90, 48 }, "UNDO", [this] { return snap("undoav") > 0.5f ? Theme::amber() : Theme::btn(); }, 9.0f, 12.0f);
    undo->icon = 4; undo->tint = true; undo->textColour = [this] { return snap("undoav") > 0.5f ? Theme::ink(Theme::amber()) : Theme::txt(); };
    undo->onClick = [this] { model().press("st_looper", "undo"); }; undo->setComponentID("t:undo");
    auto ro = [&](juce::Rectangle<int> r, const char* bus) {
        auto* v = hadd<ValueBox>(1, r, [this, bus] { return (double) snap(bus); }, [](double) {}, 0, 999, 0); v->readOnly = true; v->flat = true; v->fsize = 19.0f; };
    ro({ 244, 8, 50, 30 }, "barno"); ro({ 294, 8, 50, 30 }, "beatno"); ro({ 344, 8, 50, 30 }, "loopbars");
    // tempo
    auto* tap = hadd<Pill>(2, { 6, 6, 62, 48 }, "TAP", [] { return Theme::btn(); }, 9.0f, 8.0f);
    tap->seg = 1; tap->textColour = [] { return Theme::txt(); }; tap->setComponentID("t:tap");
    tap->onClick = [this] {
        static double last = 0; double now = juce::Time::getMillisecondCounterHiRes(); double d = now - last; last = now;
        if (d > 200 && d < 2000) model().set("bpm", std::round(600000.0 / d) / 10.0); };
    auto* rst = hadd<Pill>(2, { 68, 6, 62, 48 }, "RESET", [] { return Theme::btn(); }, 9.0f, 8.0f);
    rst->seg = 3;
    rst->onClick = [this] {
        juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::WarningIcon, "Reset everything?", "All loops of all scenes are cleared.", "Reset", "Cancel", nullptr,
            juce::ModalCallbackFunction::create([this](int r) { if (r == 1) model().press("st_looper", "rstall"); })); };
    auto* bpm = hadd<ValueBox>(2, { 138, 22, 74, 32 }, [this, &m] { return snap("smask") > 0 ? std::round(snap("ebpm") * 10) / 10 : m.get("bpm"); },
                               [&m](double v) { m.set("bpm", v); }, 30, 300, 1, [] { return Theme::blue(); });
    bpm->flat = true; bpm->fsize = 19.0f;
    auto* bts = hadd<ValueBox>(2, { 216, 22, 54, 32 }, [&m] { return m.get("beats"); }, [&m](double v) { m.set("beats", v); }, 1, 16, 0, [] { return Theme::blue(); });
    bts->flat = true; bts->fsize = 19.0f;
    auto* brs = hadd<ValueBox>(2, { 272, 22, 54, 32 }, [&m] { return m.get("bars"); }, [&m](double v) { m.set("bars", v); }, 0, 32, 0, [] { return Theme::blue(); });
    brs->flat = true; brs->fsize = 19.0f;
    auto tg = [&](juce::Rectangle<int> r, const char* t, const char* id, ColourFn on, int seg) {
        auto* p = hadd<Pill>(2, r, t, [&m, id, on] { return m.get(id) > 0.5 ? on() : Theme::btn(); }, 9.0f, 8.0f);
        p->tint = true; p->seg = seg; p->onClick = [&m, id] { m.set(id, m.get(id) > 0.5 ? 0 : 1); }; p->setComponentID("p:" + juce::String(id)); };
    tg({ 334, 6, 74, 48 }, "COUNT", "countin", [] { return Theme::amber(); }, 1);
    tg({ 408, 6, 74, 48 }, "CLICK", "clickall", [] { return Theme::red(); }, 3);
    hadd<Knob>(2, { 486, 10, 40, 40 }, [&m] { return m.get("clickvol"); }, [&m](double v) { m.set("clickvol", v); }, 0, 100, 60, [] { return Theme::red(); })->setComponentID("p:clickvol");
    // song
    auto* save = hadd<Pill>(3, { 126, 6, 48, 48 }, "SAVE", [] { return Theme::blue(); }, 8.5f, 8.0f);
    save->seg = 1; save->tint = true; save->onFn = [] { return true; };
    save->onClick = [this] { doSave(false); };
    auto* as = hadd<Pill>(3, { 174, 6, 40, 48 }, U("AS…"), [] { return Theme::btn(); }, 8.5f, 8.0f);
    as->seg = 2; as->onClick = [this] { doSave(true); };
    auto* open = hadd<Pill>(3, { 214, 6, 46, 48 }, "OPEN", [] { return Theme::btn(); }, 8.5f, 8.0f);
    open->seg = 3; open->textColour = [] { return Theme::txt(); }; open->onClick = [this] { doOpen(); };
    // the sound on / off
    auto* pw = hadd<Pill>(4, { 4, 6, 40, 48 }, "", [this] { return host.devices.getCurrentAudioDevice() != nullptr ? Theme::green() : Theme::amber(); }, 13.0f, 12.0f);
    pw->icon = 8; pw->textColour = [this] { return host.devices.getCurrentAudioDevice() != nullptr ? Theme::ink(Theme::green()) : Theme::ink(Theme::amber()); };
    pw->bg = [] { return juce::Colours::transparentBlack; };
    pw->setTooltip("the sound on / off");
    pw->onClick = [this] { if (host.devices.getCurrentAudioDevice() != nullptr) host.devices.closeAudioDevice(); else host.devices.restartLastAudioDevice(); };
}

void Canvas::buildScenes() {
    // the windows: one card of buttons
    auto win = [&](const juce::String& t, ColourFn col, std::function<void()> f, const juce::String& id) {
        auto* p = new Pill(t, std::move(col), 9.0f, 10.0f); owned.add(p); addAndMakeVisible(p);
        p->tint = true; p->textColour = nullptr; p->onClick = std::move(f); if (id.isNotEmpty()) p->setComponentID(id);
        p->bg = p->bg; winBtns.push_back(p); return p; };
    auto plain = [] { return Theme::softUI() ? Theme::btn() : juce::Colours::transparentBlack; };     // 2.3: silicone keys like every other (not bare words)
    auto txtOn = [](Pill* p) { p->textColour = [p] { auto c = p->bg(); return c.getAlpha() == 0 || c == Theme::btn() ? Theme::txt() : Theme::ink(c); }; };
    Pill* w;
    w = win("SYNTH", plain, [this] { openSynth(true); }, "t:synth"); txtOn(w);
    w = win("KEYS", plain, [this] { openKeyboard(true); }, "t:keys"); txtOn(w); w->setTooltip("KEYBOARD: a big keyboard, sampled instruments, plug-ins, MODULAR");
    w = win("STUDIO", plain, [this] { openStudio(); }, "t:studio"); txtOn(w);
    w = win("MIDI LEARN", [this, plain] { return midiLearn ? Theme::amber() : plain(); }, [this] { setMidiLearn(!midiLearn); }, "t:midilearn"); txtOn(w);
    w = win("EFFECTS", plain, [this] { openLook(true); }, "t:effects"); txtOn(w); w->setTooltip("choose the effect cards");
    w = win("SETUP", plain, [this] { openSetup(true); }, "t:setup"); txtOn(w);
    for (auto* p : winBtns) static_cast<Pill*>(p)->onFn = [p] { auto c = static_cast<Pill*>(p)->bg(); return c.getAlpha() > 0 && c != Theme::btn(); };
    for (auto* p : winBtns) { auto* pl = static_cast<Pill*>(p); juce::String up = pl->text, low = up.substring(0, 1) + up.substring(1).toLowerCase();
        if (up == "MIDI LEARN") low = "MIDI learn"; pl->dynText = [up, low] { return Theme::softUI() ? low : up; }; }
    for (int i = 0; i < 4; ++i) {
        auto* tab = hadd<Pill>(5, { 5 + i * 95, 5, 54, 34 }, juce::String::charToString((juce::juce_wchar) ('A' + i)), [this, i] {
            int sc = (int) snap("scenes"), mask = (int) snap("smask"), n = i + 1;
            if (sc % 8 == n) return Theme::green();
            if (sc / 8 == n) return Theme::amber();
            if ((mask >> i) & 1) return Theme::blue();
            return Theme::btn(); }, 15.0f, 10.0f);
        tab->seg = 1; tab->tint = true; tab->fsize = 15.0f;
        tab->onFn = [this, i] { int sc = (int) snap("scenes"); return Theme::softUI() ? (sc % 8 == i + 1 || sc / 8 == i + 1) : (sc % 8 == i + 1 || sc / 8 == i + 1 || (((int) snap("smask") >> i) & 1)); };
        tab->textColour = [this, i, tab] { auto c = tab->bg(); int mask = (int) snap("smask"); return c != Theme::btn() ? Theme::ink(c) : (((mask >> i) & 1) ? Theme::txt() : Theme::sub()); };
        tab->onClick = [this, i] { model().press("st_looper", "scene", 8, i + 1); }; tab->setComponentID("scene" + juce::String(i + 1));
        auto* cue = hadd<Pill>(5, { 59 + i * 95, 5, 36, 34 }, "", [this, i] { return pvw == i + 1 ? Theme::amber() : (Theme::softUI() ? juce::Colours::transparentBlack : Theme::btn()); }, 8.0f, 8.0f);
        cue->seg = 3; cue->tint = true; cue->icon = 5; cue->setComponentID("cue" + juce::String(i + 1));
        cue->onClick = [this, i] { pvw = pvw == i + 1 ? 0 : i + 1; engine().set("st_looper", "pvw", pvw); };
    }
    auto* nt = hadd<ValueBox>(6, { 70, 7, 56, 30 }, [this] { return snap("ntn") < 1 ? 4.0 : (double) snap("ntn"); },
                              [this](double v) { model().press("st_looper", "ntr", 16, (int) v); }, 1, 8, 0, [] { return Theme::blue(); });
    nt->flat = true; nt->fsize = 17.0f; nt->setComponentID("t:ntr");
    // 2.1: - and + beside the number (as the design)
    auto step = [this](int d) { int n = snap("ntn") < 1 ? 4 : (int) snap("ntn"); model().press("st_looper", "ntr", 16, juce::jlimit(1, 8, n + d)); };
    auto* mi = hadd<Pill>(6, { 0, 0, 30, 30 }, U("−"), [] { return Theme::btn(); }, 12.0f, 15.0f); mi->onClick = [step] { step(-1); }; mi->setComponentID("t:ntr-");
    auto* pl = hadd<Pill>(6, { 0, 0, 30, 30 }, "+", [] { return Theme::btn(); }, 12.0f, 15.0f); pl->onClick = [step] { step(1); }; pl->setComponentID("t:ntr+");
}

// 1.6: top to bottom - the strips and MASTER (filling the width), the effect map, the open family's effects
int Canvas::visibleCardCount() const { int n = 0; for (auto& d : cardTable()) n += host.visibleCards.contains(d.key); return n; }

static const int MAP_H = 58, MAP_H2 = 104;
void Canvas::layoutStrips() {
    if (!stationShown) return;
    int ntn = juce::jlimit(1, 8, (int) snap("ntn")); if (snap("ntn") < 1) ntn = 4;
    if (shotTracks > 0) ntn = shotTracks;
    int nvis = 0;
    for (int s = 0; s < NSTRIP; ++s) nvis += s < 4 ? (s < host.nLive || (host.synthInto > 0 && s == host.synthInto)) : (s - 4) < ntn;
    nvis = juce::jmax(1, nvis);
    int ntracks = 0; for (int s = 4; s < NSTRIP; ++s) ntracks += (s - 4) < ntn;
    const bool soft = Theme::softUI();
    // 2.1 SOFT: as the design - wide margins, air between the strips
    const int M = soft ? 26 : 18;
    const int perRow = portrait ? (nvis <= (soft ? 5 : 10) ? nvis : (nvis + 1) / 2) : 12, gap = soft ? (nvis > 6 ? 12 : 22) : 8, vgap = soft ? 18 : 8;
    stripRows = (nvis + perRow - 1) / perRow;
    int top = headerBottom + (soft ? 6 : 0);
    int cardsH = portrait ? juce::jlimit(420, 640, (int) (H * 0.37f)) : juce::jlimit(Theme::softUI() ? 220 : 250, 420, (int) (H * (Theme::softUI() ? 0.255f : 0.29f)));
    const int mapH = portrait ? MAP_H2 : MAP_H;
    const bool eqOpen = fxCard >= 0 && fxCard < (int) cardTable().size() && juce::String(cardTable()[(size_t) fxCard].key) == "beq";
    const int fxH = portrait ? (stripRows > 1 ? 260 : 320) + (eqOpen ? 60 : 0) : (eqOpen ? 236 : 160);
    int avail = soft ? H - top - 22 - fxH - 20 : H - top - 8 - mapH - 8 - cardsH - 8;
    stripH = juce::jlimit(soft ? 300 : 340, 640, (avail - (stripRows - 1) * vgap) / stripRows);
    // MASTER on the right of the (first) row
    int mw = soft ? (ntracks > 4 || portrait ? 150 : 204) : (ntracks > 4 || portrait ? 122 : 160);
    int rowW = W - 2 * M - mw - gap;
    int inRow0 = juce::jmin(perRow, nvis);
    int nLiveVis = 0; for (int s = 0; s < 4; ++s) nLiveVis += (s < host.nLive || (host.synthInto > 0 && s == host.synthInto));
    int sep = nLiveVis > 0 && nvis > nLiveVis && !portrait && !soft ? 10 : 0;             // a little room between the live strips and the tracks
    int sw = (rowW - (inRow0 - 1) * gap - sep) / inRow0;
    int lw = sw;
    if (!portrait && ntracks > 4 && nLiveVis > 0) { lw = juce::jmin(sw, juce::jmax(118, (int) (rowW * 0.088f))); sw = (rowW - nLiveVis * lw - (inRow0 - 1) * gap - sep) / juce::jmax(1, inRow0 - nLiveVis); }
    sw = juce::jlimit(86, 330, sw); lw = juce::jlimit(86, 330, lw);
    int idx = 0, x = M, row = 0;
    for (int s = 0; s < NSTRIP; ++s) {
        bool vis = s < 4 ? (s < host.nLive || (host.synthInto > 0 && s == host.synthInto)) : (s - 4) < ntn;
        strips[s]->setVisible(vis);
        if (!vis) continue;
        int r2 = idx / perRow;
        if (r2 != row) { row = r2; x = M; }
        if (s >= 4 && idx == nLiveVis && r2 == 0) x += sep;
        int wv = s < 4 ? lw : sw;
        auto rr = juce::Rectangle<int>(x, top + row * (stripH + vgap), wv, stripH);
        if (strips[s]->getBounds() != rr) strips[s]->setBounds(rr);
        x += wv + gap; ++idx;
    }
    auto mr = juce::Rectangle<int>(W - M - mw, top, mw, stripH);
    if (masterView && masterView->getBounds() != mr) masterView->setBounds(mr);
    if (soft) {
        auto fr = juce::Rectangle<int>(M, top + stripRows * (stripH + vgap) + 4, W - 2 * M, fxH);
        auto mapr = portrait ? fr.reduced(26, 18).withHeight(96) : fr.reduced(26, 18).withWidth(juce::jmin(520, (W - 2 * M) * 36 / 100));
        if (fr != fxPanelR || mapr != mapR) { fxPanelR = fr; mapR = mapr; if (fxMap) { static_cast<FxMap*>(fxMap.get())->compact = true; fxMap->setBounds(mapR); } if (!inLayout) layoutCards(); }
        return;
    }
    if (fxMap) static_cast<FxMap*>(fxMap.get())->compact = false;
    fxPanelR = {};
    auto mapr = juce::Rectangle<int>(18, top + stripRows * (stripH + 8), W - 36, mapH);
    if (mapr != mapR) { mapR = mapr; if (fxMap) fxMap->setBounds(mapR); if (!inLayout) layoutCards(); }
}

// the open family's cards: as many as fit at a good size (knobs for fingers), more = pages (the arrows on the map)
void Canvas::layoutCards() {
    if (!stationShown) return;
    if (!inLayout) { inLayout = true; layoutStrips(); inLayout = false; }
    for (auto* p : pagePills) p->setVisible(false);
    auto vis = familyCards(fxFamily);
    if (vis.isEmpty()) for (int f = 0; f < NFAM; ++f) if (!familyCards(f).isEmpty()) { fxFamily = f; vis = familyCards(f); break; }
    if (Theme::softUI() && !fxPanelR.isEmpty()) {           // 2.1: one effect open, beside the families
        if (!vis.contains(fxCard)) fxCard = vis.isEmpty() ? -1 : vis[0];
        auto area = portrait ? fxPanelR.reduced(26, 18).withTrimmedTop(110) : fxPanelR.reduced(26, 18).withTrimmedLeft(mapR.getWidth() + 40);
        for (int i = 0; i < cards.size(); ++i) {
            auto* cv = cards[i]; bool show = i == fxCard;
            cv->rowMode = true; cv->setTransform({});
            if (show) { cv->setBounds(area); cv->resized(); }
            cv->setVisible(show);
        }
        numCardPages = 1; cardPage = 0; cardsPerPage = 1;
        if (fxMap) fxMap->repaint();
        repaint(); return;
    }
    for (auto* cv : cards) if (cv->rowMode) { cv->rowMode = false; cv->resized(); }
    int top = mapR.getBottom() + 8, gap = 10;
    int availW = W - 36, availH = H - top - 10;
    // rows of cards (as many as their smallest good width allows); a tall screen shows two rows; more = pages
    std::vector<std::pair<int, int>> rowsV;      // first, count
    for (int i = 0; i < vis.size();) {
        int used = 0, n = 0;
        while (i + n < vis.size()) { int mwid = cards[vis[i + n]]->minWidth(); if (n > 0 && used + gap + mwid > availW) break; used += (n ? gap : 0) + mwid; ++n; }
        rowsV.push_back({ i, n }); i += n;
    }
    if (rowsV.empty()) rowsV.push_back({ 0, 0 });
    int maxRows = availH >= 480 && rowsV.size() > 1 ? 2 : 1;
    numCardPages = ((int) rowsV.size() + maxRows - 1) / maxRows;
    cardPage = juce::jlimit(0, numCardPages - 1, cardPage);
    cardsPerPage = juce::jmax(1, rowsV[0].second * maxRows);
    for (auto* c : cards) c->setVisible(false);
    int r0 = cardPage * maxRows, nr = juce::jmin(maxRows, (int) rowsV.size() - r0);
    int rh = (availH - (nr - 1) * gap) / juce::jmax(1, nr);
    for (int ri = 0; ri < nr; ++ri) {
        auto pg = rowsV[(size_t) (r0 + ri)];
        float wsum = 0; for (int k = 0; k < pg.second; ++k) wsum += cards[vis[pg.first + k]]->weight();
        std::vector<int> ws; int total = 0;
        for (int k = 0; k < pg.second; ++k) {
            auto* cv = cards[vis[pg.first + k]];
            int w = (int) ((availW - (pg.second - 1) * gap) * cv->weight() / juce::jmax(0.01f, wsum));
            w = juce::jmin(w, cv->cols() * 150 + 60); ws.push_back(w); total += w + (k ? gap : 0);
        }
        int x = 18 + (availW - total) / 2;
        for (int k = 0; k < pg.second; ++k) {
            auto* cv = cards[vis[pg.first + k]];
            cv->setTransform({});
            cv->setBounds(x, top + ri * (rh + gap), ws[(size_t) k], rh);
            cv->setVisible(true); x += ws[(size_t) k] + gap;
        }
    }
    if (fxMap) fxMap->repaint();
    repaint();
}

void Canvas::themeChanged() {
    fxPanelR = {}; mapR = {}; layoutStrips(); layoutCards();
    if (auto* sh = findParentComponentOfClass<AppShell>()) sh->resized();
    for (auto* sv : strips) sv->resized();
    if (masterView) masterView->resized();
    if (auto* top = getTopLevelComponent()) { top->repaint(); if (auto* w = dynamic_cast<juce::DocumentWindow*>(top)) w->setBackgroundColour(Theme::bg()); }
    sendLookAndFeelChange(); repaint();
}
void Canvas::openSetup(bool show) { setup->setVisible(show); if (show) setup->toFront(true); }
void Canvas::openMic(bool show) { if (auto* mc = findParentComponentOfClass<MainComponent>()) mc->showMic(show); }
void Canvas::openLook(bool show) { look->setVisible(show); if (show) look->toFront(true); }
void Canvas::openSpatial(bool show) { spatial->setVisible(show); if (show) spatial->toFront(true); }
void Canvas::openOutputs() { spatial->showTab(0); openSpatial(true); }
void Canvas::openKeyboard(bool show) { keyboardWin->setVisible(show); if (show) keyboardWin->toFront(true); }
void Canvas::keyboardSearch(const juce::String& q) { openKeyboard(true); keyboardWin->setSearch(q); }
void Canvas::openModular(bool show) { modularWin->setVisible(show); if (show) { modularWin->toFront(true); modularWin->rebuild(); } }
void Canvas::synthPage(int p) { synthWin->setPage(p); if (p == 3) { synthWin->keysMode = 1; } }
void Canvas::synthKeys(int m, bool edit) { synthWin->setKeysMode(m, edit); }
void Canvas::synthPreset(int i) { synthWin->loadPreset(i); }
int Canvas::synthPresetIndex() const { return synthWin->presetIndex; }
void Canvas::showStation(bool on) {
    if (stationShown == on) return;
    stationShown = on;
    for (auto& k : hk) k.c->setVisible(on && k.grp >= 5);
    for (auto* b : winBtns) { auto id = b->getComponentID(); b->setVisible(on && id != "t:synth" && id != "t:keys" && id != "t:studio" && !(inShell && id == "t:setup")); }
    for (auto* s : strips) s->setVisible(on);
    if (masterView) masterView->setVisible(on);
    if (fxMap) fxMap->setVisible(on);
    for (auto* c : cards) c->setVisible(false);
    if (on) { layoutHeader(); layoutStrips(); layoutCards(); }
    repaint();
}
bool Canvas::synthOpen() const { return synthWin && synthWin->isVisible(); }
bool Canvas::keyboardOpen() const { return keyboardWin && keyboardWin->isVisible(); }
bool Canvas::modularOpen() const { return modularWin && modularWin->isVisible(); }
bool Canvas::spatialOpen() const { return spatial && spatial->isVisible(); }
void Canvas::openSynth(bool show) { synthWin->setVisible(show); if (show) synthWin->toFront(true); }

static void saveFailed(AudioHost& host) {
    juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::WarningIcon).withTitle("The session was not saved")
                                     .withMessage(host.status + juce::String::fromUTF8("\n\nNothing was lost: it is still open. Try again, or Save as… somewhere else.")).withButton("OK"), nullptr);
}
void Canvas::doSave(bool askName) {
    if (!askName && host.songFolder.isDirectory()) { if (!host.saveSong(host.songFolder)) saveFailed(host); return; }
   #if JUCE_IOS
    auto* w = new juce::AlertWindow("Save the song", "Its name:", juce::MessageBoxIconType::NoIcon);
    w->addTextEditor("name", host.songFolder.isDirectory() ? host.songFolder.getFileName() : juce::String("my song"));
    w->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey)); w->addButton("Cancel", 0);
    w->enterModalState(true, juce::ModalCallbackFunction::create([this, w](int r) {
        auto n = juce::File::createLegalFileName(w->getTextEditorContents("name").trim());
        if (r == 1 && n.isNotEmpty() && !host.saveSong(songsDir().getChildFile(n))) saveFailed(host); }), true);
   #else
    chooseFile("Save the song: choose a name (a folder with that name is made)", "*", true,
               [this](juce::File f) { if (!host.saveSong(f.withFileExtension(""))) saveFailed(host); });
   #endif
}

// ===================================================================== 2.6: SESSIONS
double Canvas::tempoNow() { return host.engine.snap("smask").v.load() > 0 ? std::round(host.engine.snap("ebpm").v.load() * 10) / 10 : host.model.get("bpm"); }
void Canvas::saveSession(std::function<void()> after) {
    if (host.songFolder.isDirectory()) { if (host.saveSong(host.songFolder)) { if (after) after(); } else saveFailed(host); return; }
    saveNewSession(std::move(after));
}
void Canvas::saveNewSession(std::function<void()> after) {
    auto suggestion = host.songFolder.isDirectory() ? host.songFolder.getFileName() + " 2" : sessions::suggestName(tempoNow());
    auto* w = new juce::AlertWindow("Save the session", "It goes into your SESSIONS (on the home screen). Its name:", juce::MessageBoxIconType::NoIcon);
    w->addTextEditor("name", suggestion);
    w->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey)); w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    if (auto* ed = w->getTextEditor("name")) ed->selectAll();
    w->enterModalState(true, juce::ModalCallbackFunction::create([this, w, after](int r) {
        auto n = juce::File::createLegalFileName(w->getTextEditorContents("name").trim());
        if (r != 1) return;
        if (n.isEmpty()) n = sessions::suggestName(tempoNow());
        if (host.saveSong(sessions::uniqueFolder(n))) { if (after) after(); } else saveFailed(host); }), true);
}
void Canvas::saveMenu(juce::Component* from) {
    juce::PopupMenu m;
    bool has = host.songFolder.isDirectory();
    m.addSectionHeader(has ? juce::String("Session: ") + host.songFolder.getFileName() : juce::String("A new session"));
    m.addItem(1, has ? juce::String::fromUTF8("Save session") : juce::String::fromUTF8("Save session…"), true, false);
    m.addItem(2, juce::String::fromUTF8("Save as a new session…"));
    m.addItem(3, juce::String::fromUTF8("Save as… (anywhere on your computer)"));
    m.addSeparator();
    m.addItem(4, juce::String::fromUTF8("Open SESSIONS ▸"));
    juce::Component::SafePointer<Canvas> safe(this);
    auto opts = juce::PopupMenu::Options(); if (from) opts = opts.withTargetComponent(from);
    m.showMenuAsync(opts, [safe](int r) { if (!safe) return;
        if (r == 1) safe->saveSession(); else if (r == 2) safe->saveNewSession(); else if (r == 3) safe->doSave(true);
        else if (r == 4) safe->command(cmdSessions); });
}
void Canvas::askSaveThen(std::function<void()> then) {
    if (!host.unsavedLoops()) { then(); return; }
    auto opts = juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::QuestionIcon).withTitle("Save the session first?")
                    .withMessage("Your loops are not saved yet.").withButton("Save").withButton("Don't save").withButton("Cancel");
    juce::Component::SafePointer<Canvas> safe(this);
    juce::AlertWindow::showAsync(opts, [safe, then](int r) { if (!safe) return;
        if (r == 2) then(); else if (r == 1) safe->saveSession(then); });
}

// keys and page-turner pedals (they send arrow / page keys): the hands stay on the instrument
bool Canvas::keyPressed(const juce::KeyPress& k) {
    const auto code = k.getKeyCode(); const bool cmd = k.getModifiers().isCommandDown(), shift = k.getModifiers().isShiftDown();
    // app shortcuts work everywhere
    if (code == juce::KeyPress::F1Key) { command(cmdHelp); return true; }
    if (cmd && code == 'N') { command(cmdNewSong); return true; }
    if (cmd && code == 'E') { command(cmdExport); return true; }
    if (cmd && code == 'T') { command(cmdStudio); return true; }
    if (cmd && code == 'R') { command(cmdRecordShow); return true; }
    if (cmd && shift && code == 'L') { command(cmdToggleLight); return true; }
    if (cmd && code == 'L') { command(cmdMidiLearn); return true; }
    if (cmd && code == 'M') { command(cmdMinimise); return true; }
    if (cmd && code == ',') { command(cmdSetup); return true; }
    if (cmd && k.getModifiers().isCtrlDown() && code == 'F') { command(cmdFullScreen); return true; }
    if (anyOverlay()) return false;
    if (cmd && code == 'S') { if (k.getModifiers().isShiftDown()) doSave(true); else saveSession(); return true; }
    if (cmd && code == 'O') { doOpen(); return true; }
    if (cmd && code == 'Z') { host.doAction(AudioHost::ActUndo); return true; }
    if (cmd) return false;
    if (code == juce::KeyPress::spaceKey || code == juce::KeyPress::downKey) { host.doAction(AudioHost::ActPlay); return true; }
    if (code == juce::KeyPress::rightKey || code == juce::KeyPress::pageDownKey || code == juce::KeyPress::returnKey) { host.doAction(AudioHost::ActRec); return true; }
    if (code == juce::KeyPress::leftKey || code == juce::KeyPress::pageUpKey || code == juce::KeyPress::backspaceKey) { host.doAction(AudioHost::ActUndo); return true; }
    if (code == juce::KeyPress::upKey || code == juce::KeyPress::tabKey) { host.doAction(AudioHost::ActScene); return true; }
    if (code >= '1' && code <= '4') { model().press("st_looper", "scene", 8, code - '0'); return true; }
    if (k.getTextCharacter() == 'k' || k.getTextCharacter() == 'K') { openSynth(true); return true; }
    return false;
}

void Canvas::timerCallback() {
    model().tick();
    host.pollImport();
    if (!isVisible()) return;                                        // the phone view is showing
    if (++menuTick % 30 == 0 && menu) menu->menuItemsChanged();      // the Mac menu bar follows (recent songs, ticks)
    if (host.sigSettle > 0 && --host.sigSettle == 0) host.savedSignature = host.loopsSignature();
    if (!stationShown) return;
    layoutStrips();
    for (auto* s : strips) if (s->isVisible()) s->update();
    if (masterView) masterView->update();
    for (auto* c : cards) if (c->isVisible()) c->update();
    if (fxMap && menuTick % 6 == 0) fxMap->repaint();
    if (!inputSeen && engine().peak("live_in1") > 0.003f) inputSeen = true;
    host.pollImport();
    for (auto* o : owned) o->repaint();
    if (isShowing() && !setup->isVisible() && !synthWin->isVisible() && !look->isVisible() && juce::Component::getCurrentlyFocusedComponent() == nullptr) grabKeyboardFocus();
    repaint(0, 0, W, headerBottom);
}

void Canvas::resized() {}

void Canvas::paint(juce::Graphics& g) {
    if (Theme::glass()) Theme::backdrop(g, getLocalBounds());
    else {
        g.fillAll(Theme::bg());
        // a soft light from the top (the new design)
        g.setGradientFill(juce::ColourGradient(Theme::bg().brighter(Theme::lightMode() ? 0.025f : 0.10f), W * 0.5f, 0.0f, Theme::bg(), W * 0.5f, H * 0.75f, true));
        g.fillRect(getLocalBounds());
    }
    if (!stationShown) return;
    if (Theme::softUI()) {          // 2.1: the soft shade under every raised panel (the panels draw only their face)
        auto shade = [&](juce::Component* cp) { if (cp != nullptr && cp->isVisible()) softShadow(g, cp->getBounds().toFloat(), 28.0f, 12.0f); };
        for (auto* sv : strips) shade(sv);
        shade(masterView.get());
        if (!fxPanelR.isEmpty()) softRaised(g, fxPanelR.toFloat(), 32.0f, 12.0f, Theme::card());
    }
    if (!inShell) paintTop(g);
    paintScenes(g);
    drawSoftShades(g, *this);
    return;
    if (!inShell) paintTop(g);
    paintScenes(g);
}
void Canvas::paintTop(juce::Graphics& g) {
    for (int k : { 1, 2, 3, 4 }) drawPanel(g, grpR[k].toFloat(), 16.0f);
    auto at = [&](int grp, int x, int y, int w, int h) { return juce::Rectangle<int>(grpR[grp].getX() + x, grpR[grp].getY() + y, w, h); };
    // ARCO, is the sound on, is the input heard
    label(g, "ARCO", at(0, 0, 2, 90, 28), 21.0f, Theme::txt(), 2);
    label(g, U("▾"), at(0, 74, 6, 20, 22), 9.0f, Theme::sub(), 0);
    bool running = engine().cpu.load() > 0.0001f && host.devices.getCurrentAudioDevice() != nullptr;
    auto stc = running ? Theme::green() : Theme::amber();
    g.setColour(stc); g.fillEllipse(at(0, 0, 36, 7, 7).toFloat());
    label(g, running ? U("engine running") : U("audio off · press ⏻"), at(0, 11, 31, 125, 16), 8.0f, Theme::ink(stc), 1);
    if (model().get("prac") >= 99.5) label(g, inputSeen ? U("input 1 → looper ✓") : "input 1: waiting", at(0, 0, 45, 132, 14), 7.5f, inputSeen ? Theme::ink(Theme::green()) : Theme::sub());
    // the position screen
    auto scr = at(1, 240, 6, 154, 48);
    g.setColour(Theme::scr()); g.fillRoundedRectangle(scr.toFloat(), 12.0f);
    const char* L[3] = { "BAR", "BEAT", "LOOP" };
    for (int i = 0; i < 3; ++i) label(g, L[i], at(1, 244 + i * 50, 38, 50, 12), 6.8f, Theme::sub(), 2, juce::Justification::centred);
    float prac = (float) model().get("prac");
    if (prac < 99.5f) label(g, "PRACTICE " + juce::String((int) prac) + " %", at(0, 0, 45, 132, 14), 7.5f, Theme::amber(), 2);
    // tempo labels
    label(g, "BPM", at(2, 138, 6, 74, 14), 7.0f, Theme::sub(), 2, juce::Justification::centred);
    label(g, "BEATS", at(2, 216, 6, 54, 14), 7.0f, Theme::sub(), 2, juce::Justification::centred);
    label(g, "BARS", at(2, 272, 6, 54, 14), 7.0f, Theme::sub(), 2, juce::Justification::centred);
    // the song
    label(g, "SONG", at(3, 14, 8, 100, 12), 7.0f, Theme::sub(), 2);
    label(g, host.songFolder.isDirectory() ? host.songFolder.getFileName() : juce::String("new song"), at(3, 14, 20, 108, 20), 12.0f, Theme::txt(), 2);
    label(g, host.status, at(3, 14, 40, 108, 13), 7.0f, Theme::sub());
}
void Canvas::paintScenes(juce::Graphics& g) {
    if (Theme::softUI()) { for (int k : { 5, 6 }) softWell(g, grpR[k].toFloat(), grpR[k].getHeight() * 0.5f); }
    else for (int k : { 5, 6, 7 }) drawPanel(g, grpR[k].toFloat(), 14.0f);
    auto at = [&](int grp, int x, int y, int w, int h) { return juce::Rectangle<int>(grpR[grp].getX() + x, grpR[grp].getY() + y, w, h); };
    const bool soft = Theme::softUI(); const int gh = grpR[6].getHeight();
    mlabel(g, "TRACKS", at(6, 16, 0, 60, gh), 7.5f, Theme::sub());
    if (!soft) { g.setColour(Theme::line()); g.fillRect(at(6, 132, 11, 1, 22)); }
    int s = model().selected;
    mlabel(g, soft ? juce::String("SEND") : U("SEND ▸"), at(6, soft ? 200 : 142, 0, 46, gh), 7.5f, Theme::sub());
    if (soft) { auto nr2 = at(6, 244, 5, 76, gh - 10).toFloat(); softRaised(g, nr2, nr2.getHeight() * 0.5f, 3.0f, Theme::btn()); }
    label(g, s < 4 ? (soft ? "Live " : "LIVE ") + juce::String(s + 1) : (soft ? "Track " : "TRACK ") + juce::String(s - 3), at(6, soft ? 244 : 188, 0, soft ? 76 : 60, gh), soft ? 11.0f : 10.5f, Theme::txt(), soft ? 1 : 2, soft ? juce::Justification::centred : juce::Justification::centredLeft);
    if (juce::Time::getMillisecondCounterHiRes() < flashUntil) {
        auto r = grpR[8].reduced(0, 4).toFloat();
        g.setColour(Theme::amber()); g.fillRoundedRectangle(r, 10.0f);
        label(g, flash, r.toNearestInt(), 10.0f, Theme::textOn(Theme::amber()), 2, juce::Justification::centred);
    }
}

} // namespace arco
