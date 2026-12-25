#include "canvas.h"
#include "timecode.h"

#include <QAccessible>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QTextLayout>
#include <QToolTip>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace Lyrics {
namespace {
struct Typeset {
    std::unique_ptr<QTextLayout> layout;
    qreal height = 0;
    void set(const QString &text, const QFont &font, qreal width, Qt::Alignment align, bool balance)
    {
        if (text.isEmpty()) return;
        layout = std::make_unique<QTextLayout>(QString(text).replace('\n', QChar::LineSeparator), font);
        layout->setCacheEnabled(true);
        QTextOption opts;
        opts.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        opts.setAlignment(align);
        layout->setTextOption(opts);
        auto wrap=[&](qreal measure) {
            const qreal left=align==Qt::AlignRight ? width-measure :
                             align==Qt::AlignHCenter ? (width-measure)/2 : 0.;
            height=0;
            layout->beginLayout();
            for (;;) {
                auto line = layout->createLine();
                if (!line.isValid()) break;
                line.setLineWidth(measure);
                line.setPosition(QPointF(left,height));
                height += std::ceil(line.height());
            }
            layout->endLayout();
            return layout->lineCount();
        };
        const int count=wrap(width);
        // Reflow a short tail without inserting characters into the timed UTF-16 text.
        if (balance && count>=2 && count<=4 && !text.contains('\n') &&
            !text.contains(QChar::LineSeparator) && layout->lineAt(count-1).naturalTextWidth()<width*.62) {
            qreal low=width*(count-1)/count, high=width;
            for (int pass=0;pass<4;++pass) {
                const auto mid=(low+high)/2;
                if (wrap(mid)>count) low=mid;
                else high=mid;
            }
            wrap(high);
        }
    }

    void draw(QPainter &p, QPointF pos, const QColor &color) const
    {
        if (!layout) return;
        p.setPen(color);
        layout->draw(&p,pos);
    }

    void reveal(QPainter &p, QPointF pos, const Line &lyric, qint64 time, bool animate) const
    {
        if (!layout) return;
        const auto cursor = lyric.progress(time);
        auto wordIt = std::upper_bound(lyric.words.cbegin(), lyric.words.cend(), time, [](qint64 t, const Word &w){
            return t < w.start;
        });
        const Word *word = wordIt == lyric.words.cbegin() ? nullptr : &*std::prev(wordIt);
        const double elapsed = word ? lyric_fraction(time, word->start, word->end) : 0;
        const double rise = animate && word ? std::sin(elapsed * 3.14159265) : 0.;
        const double sustain = word ? qBound(0., (word->end-word->start-360.)/650.,1.) : 0.;
        for (int i=0;i<layout->lineCount();++i) {
            const auto line = layout->lineAt(i);
            const int begin = line.textStart();
            const int end = begin + line.textLength();
            if (cursor <= begin) {
                p.setPen(white(.52));
                line.draw(&p,pos);
                continue;
            }
            if (cursor >= end) {
                p.setPen(white());
                line.draw(&p,pos);
                continue;
            }
            int character = qFloor(cursor);
            if (!layout->isValidCursorPosition(character))
                character=qMax(begin,layout->previousCursorPosition(character));
            const int next=qMin(end,layout->nextCursorPosition(character));
            const double x0 = line.cursorToX(character);
            const double x1 = line.cursorToX(next);
            const bool rtl = line.cursorToX(begin) > line.cursorToX(end);
            const double x = pos.x() + x0 + (x1-x0) * (cursor-character)/qMax(1,next-character);
            const qreal feather = qMax(4., layout->font().pixelSize()*.28);
            const QPointF a(x + (rtl ? feather : -feather),0), b(x + (rtl ? -feather : feather),0);
            QLinearGradient blend(a,b);
            blend.setColorAt(0, Qt::white);
            blend.setColorAt(1, white(.52));
            p.setPen(QPen(QBrush(blend),1));
            if (!word || !animate || rise < .02) {
                line.draw(&p,pos);
                continue;
            }
            const qreal start = line.cursorToX(qMax(begin,word->from));
            const qreal stop = line.cursorToX(qMin(end,word->from + word->count));
            const qreal lift=rise*layout->font().pixelSize()*(.048+.049*sustain);
            const QRectF span(pos.x() + qMin(start,stop),pos.y()+line.y()-lift-3,std::abs(stop-start),line.height()+lift+6);
            p.save();
            const auto area = QRectF(pos.x()+line.x()-5,span.top(),line.width()+10,span.height());
            QPainterPath cutout;
            cutout.setFillRule(Qt::OddEvenFill);
            cutout.addRect(area);
            cutout.addRect(span);
            p.setClipPath(cutout,Qt::IntersectClip);
            line.draw(&p,pos);
            p.restore();
            p.save();
            p.setClipRect(span,Qt::IntersectClip);
            QPointF raised = pos - QPointF(0,lift);
            if (sustain*rise > .04) {
                p.save();
                p.setPen(white(.065*sustain*rise));
                const auto radius=layout->font().pixelSize()*.075;
                for (int j=0;j<8;++j) {
                    const auto angle = j*3.14159265/4;
                    line.draw(&p,raised+QPointF(std::sin(angle)*radius,std::cos(angle)*radius));
                }
                p.restore();
            }
            line.draw(&p,raised);
            p.restore();
        }
    }
};
}

struct Canvas::Row {
    Typeset main, translation, phonetic;
    double top = 0, height = 0;
    Qt::Alignment align = Qt::AlignLeft;
    bool hidden = false;
    double middle() const { return top + height * .5; }
};

Canvas::Canvas(Playback &player, const Style &s, QWidget *parent) : QWidget(parent), play(player), look(s)
{
    setObjectName("lyricsCanvas");
    setAccessibleName(QStringLiteral("滚动歌词"));
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    lookup = new QPushButton(this);
    lookup->setObjectName("emptyLookup");
    lookup->setStyleSheet("QPushButton {border:none; border-radius:19px; padding:0; background:rgba(255,255,255,234); color:#162221; font-weight:600;} QPushButton:hover{background:white;}");
    local = new QPushButton(this);
    local->setObjectName("emptyImport");
    local->setStyleSheet("QPushButton {border:1px solid rgba(255,255,255,112); border-radius:19px; padding:0; background:rgba(0,0,0,38); color:white;} QPushButton:hover{background:rgba(255,255,255,36);}");
    connect(lookup,&QPushButton::clicked,this,[this]{
        if (play.identity().isEmpty()) emit sampleRequested(); else emit searchRequested();
    });
    connect(local,&QPushButton::clicked,this,[this]{
        if (play.identity().isEmpty()) emit accountRequested(); else emit importRequested();
    });
    connect(&play,&Playback::lyricsChanged,this,&Canvas::resetLayout);
    connect(&play,&Playback::positionReset,this,[this] { returnToSong(); tick(); });
    resume.setSingleShot(true);
    resume.setInterval(4200);
    connect(&resume,&QTimer::timeout,this,&Canvas::returnToSong);
    timer.setTimerType(Qt::PreciseTimer);
    timer.setInterval(16);
    connect(&timer,&QTimer::timeout,this,[this]{
        if (!play.playing()) update();
        if (motion.elapsed() > 680) { startY=endY; oldFocus=focused; timer.stop(); }
    });
    resetLayout();
}
Canvas::~Canvas() = default;

void Canvas::placeActions()
{
    const bool waiting=play.identity().isEmpty();
    lookup->setText(waiting ? QStringLiteral("预览示例") : QStringLiteral("搜索歌词"));
    local->setText(waiting ? QStringLiteral("连接 Spotify") : QStringLiteral("导入歌词"));
    const int y=qMin(height()-44,height()/2+55);
    lookup->setGeometry(width()/2-126,y,119,38);
    local->setGeometry(width()/2+7,y,119,38);
    lookup->setVisible(rows.empty());
    local->setVisible(rows.empty());
}

void Canvas::setDocked(bool enabled)
{
    if (docked==enabled) return;
    docked=enabled;
    resetLayout();
}

void Canvas::resetLayout()
{
    softRows.clear();
    rows.clear();
    resume.stop();
    timer.stop();
    hovered = pressed = -1;
    if (manual) { manual = false; emit browseChanged(false); }
    const auto &doc = play.document();
    const int body = qMax(42, width() - 54);
    const bool immersive=!look.theater && !docked;
    const int size = docked ? qBound(16,qRound(look.size*.54),34)
                            : qBound(17, qRound(look.size * qBound(.74, width() / 490., 1.15)), 80);
    double y=0;
    rows.reserve(doc.lines.size());
    for (const auto &lyric : doc.lines) {
        auto item = std::make_unique<Row>();
        item->top = y;
        item->hidden = lyric.harmony && !look.showHarmony;
        if (!item->hidden) {
            const int mainSize = qRound(size * (lyric.harmony ? .7 : 1.));
            const auto family = look.family;
            item->align = look.alignment == 1 ? Qt::AlignHCenter :
                          look.alignment == 2 || (look.duet && lyric.right) ? Qt::AlignRight : Qt::AlignLeft;
            item->main.set(lyric.text,textFont(mainSize,QFont::Bold,family),body,item->align,immersive);
            item->height = lyric.text.isEmpty() ? mainSize*.95 : item->main.height;
            if (look.phonetic && !lyric.phonetic.isEmpty()) {
                item->phonetic.set(lyric.phonetic,textFont(qMax(12,qRound(mainSize*.47)),QFont::Medium,family),body,item->align,immersive);
                item->height += item->phonetic.height + 3;
            }
            if (look.translate && !lyric.translation.isEmpty()) {
                const int secondary=qMax(13,qRound(mainSize*(immersive?.50:.55)));
                item->translation.set(lyric.translation,textFont(secondary,immersive?QFont::Medium:QFont::DemiBold,family),body,item->align,immersive);
                item->height += item->translation.height + 4;
            }
            y += item->height + qMax(10., mainSize * (look.theater ? .56 : .72));
        }
        rows.emplace_back(std::move(item));
    }
    centerY = height() * (look.theater ? .43 : .46);
    placeActions();
    focused = -1;
    moveTo(play.currentLine(),true);
    update();
}

void Canvas::resizeEvent(QResizeEvent *e)
{
    QWidget::resizeEvent(e);
    if (e->size().width() != e->oldSize().width()) resetLayout();
    else {
        centerY=height()*(look.theater?.43:.46);
        if (!manual && focused>=0) scrollTo(targetY(focused),true);
        placeActions();
        update();
    }
}

double Canvas::motionAt(int i) const
{
    if (!timer.isActive() || !look.animate) return 1;
    if (manual) return lyric_ease(motion.elapsed()/245.);
    if (look.theater || docked)
        return lyric_ease((motion.elapsed()-qBound(0,i-focused+2,5)*18.)/530.);
    const int direction=focused<oldFocus ? -1 : 1;
    const double stagger=qBound(0,(i-focused)*direction+1,5)*22.;
    const double u=qBound(0.,(motion.elapsed()-stagger)/550.,1.);
    // Critically damped motion with zero initial speed, normalized at the end.
    return (1.-(1.+8.*u)*std::exp(-8.*u))/(1.-9.*std::exp(-8.));
}

qreal Canvas::offsetAt(int i) const
{
    return startY + (endY-startY)*motionAt(i);
}

qreal Canvas::targetY(int i) const
{
    const auto &row=*rows[i];
    if (row.height<=height()*.8 || !row.main.layout || look.theater || docked || !look.words)
        return row.middle();
    const auto &line=play.document().lines[i];
    if (line.words.isEmpty()) return row.middle();
    // A single timed verse can be taller than a compact window. Follow its
    // visual line while retaining the original index for seeking and export.
    const int cursor=qBound(0,qFloor(line.progress(play.lyricPosition())),int(line.text.size())-1);
    const auto part=row.main.layout->lineForTextPosition(cursor);
    if (!part.isValid()) return row.middle();
    return row.top+qBound(centerY*.8,part.y()+part.height()/2.,row.height-(height()-centerY)*.8);
}

void Canvas::scrollTo(qreal y, bool instant)
{
    if (rows.empty()) return;
    startY = offsetAt(qMax(focused,0));
    const auto &first=*rows.front(), &last=*rows.back();
    endY = qBound(qMin(first.middle(),first.top+centerY*.8),y,
                  qMax(last.middle(),last.top+last.height-(height()-centerY)*.8));
    if (!look.animate || instant || qAbs(endY - startY) < .25) {
        timer.stop();
        startY = endY;
        oldFocus=focused;
    } else {
        motion.restart();
        timer.start();
    }
    update();
}

void Canvas::moveTo(int i, bool instant)
{
    if (rows.empty()) { focused=-1; return; }
    i = qBound(-1,i,int(rows.size())-1);
    while (i>0 && rows[i]->hidden) --i;
    oldFocus = focused;
    focused = i;
    if (!manual) scrollTo(targetY(qMax(0,i)), instant || qAbs(i-oldFocus)>4);
    if (i >= 0) {
        const auto &text = play.document().lines.at(i).text;
        setAccessibleDescription(text);
        emit activeTextChanged(text);
    }
}

void Canvas::tick()
{
    if (rows.empty() || !isVisible()) return;
    int index = play.currentLine();
    while (index>0 && index<int(rows.size()) && rows[index]->hidden) --index;
    if (index != focused) moveTo(index,false);
    else if (!manual && focused>=0 && rows[focused]->height>height()*.8) {
        const auto y=targetY(focused);
        if (std::abs(y-endY)>.5) scrollTo(y,false);
    }
    if (timer.isActive()) { update(); return; }
    if (play.playing() && focused >= 0) {
        const auto &line = play.document().lines[focused];
        if ((look.words && !line.words.isEmpty()) || line.text.isEmpty() || !line.active(play.lyricPosition())) {
            for (int n = qMax(0,focused-2); n <= qMin(focused+2,int(rows.size())-1); ++n)
                if (n==focused || play.document().lines[n].active(play.lyricPosition()))
                    update(rectFor(n).adjusted(-10,-15,10,15).toAlignedRect());
        }
    }
}

QRectF Canvas::rectFor(int i) const
{
    if (i < 0 || i >= int(rows.size()) || rows[i]->hidden) return {};
    const auto &row = *rows[i];
    return QRectF(5., centerY + row.top - offsetAt(i), width()-10., row.height);
}

void Canvas::paintRow(QPainter &p, int i, const QRectF &box, qint64 now)
{
    const auto &line = play.document().lines[i];
    auto &row = *rows[i];
    const bool current = i == focused;
    const bool immersive=!look.theater && !docked;
    const bool active = line.active(now) || (immersive && current && now>=line.end &&
        i+1<rows.size() && play.document().lines[i+1].start-line.end<=650);
    const bool hover = i == hovered && play.canSeek() && play.document().timed;
    const double middle = box.center().y();
    double fade = 1.;
    if (!manual && !hover && !(active && row.height>height()*.8)) {
        const double distance = qMin(middle, height()-middle);
        fade = qBound(.04,(distance + row.height*.3) / qMax(45.,height()*.24),1.);
    }
    if (row.hidden || fade < .03) return;
    double emphasis = active ? 1. : 0.;
    if (i == oldFocus && !active) emphasis = 1. - motionAt(i);
    if (current && active && oldFocus != focused) emphasis = motionAt(i);
    if (!play.document().timed) emphasis = .72;
    if (hover) emphasis = qMax(.75,emphasis);
    double opacity = look.theater ? .67 : (line.start > now ? .46 : .38);
    if (manual) opacity = .76;
    const double scale = look.theater ? 1 : .945 + .055*emphasis;
    p.save();
    if (hover) {
        p.setPen(Qt::NoPen);
        p.setBrush(white(.08));
        p.drawRoundedRect(box.adjusted(0,-7,0,7),11,11);
        drawGlyph(p,"play",QRectF(8,middle-7,14,14),white(.87));
    }
    p.setOpacity(fade);
    const qreal origin = row.align == Qt::AlignHCenter ? width()*.5 : row.align == Qt::AlignRight ? width()-27 : 27;
    p.translate(origin,middle);
    p.scale(scale,scale);
    p.translate(-origin,-row.height*.5);
    QPointF pos(27,0);
    if (immersive && play.document().timed && !manual && !hover && !active &&
        !line.text.isEmpty() && row.height<height() && emphasis<.995) {
        // Render once at layout scale, then filter into a small, bounded cache.
        // The currently sung text always uses native-resolution glyphs.
        if (!softRows.contains(i)) {
            QImage layer(width(),qCeil(row.height),QImage::Format_ARGB32_Premultiplied);
            layer.fill(Qt::transparent);
            QPainter ink(&layer);
            ink.setRenderHint(QPainter::TextAntialiasing);
            row.main.draw(ink,pos,Qt::white);
            QPointF sub=pos+QPointF(0,row.main.height);
            if (row.phonetic.layout) {
                sub.ry()+=3;
                row.phonetic.draw(ink,sub,white(.68));
                sub.ry()+=row.phonetic.height;
            }
            if (row.translation.layout) row.translation.draw(ink,sub+QPointF(0,4),white(.77));
            ink.end();
            auto *image=new QImage(layer.scaledToWidth(qMax(1,qRound(width()*.42)),Qt::SmoothTransformation));
            softRows.insert(i,image,int(image->sizeInBytes()));
        }
        if (const auto *base=softRows.object(i)) {
            QImage texture=*base;
            const qreal edge=qMin(80.,height()*.17);
            if (box.top()<edge || box.bottom()>height()-edge) {
                const qreal factor=texture.height()/(row.height*scale);
                QLinearGradient mask(0,texture.height()/2.-middle*factor,
                                     0,texture.height()/2.+(height()-middle)*factor);
                mask.setColorAt(0,Qt::transparent);
                mask.setColorAt(edge/height(),Qt::white);
                mask.setColorAt(1.-edge/height(),Qt::white);
                mask.setColorAt(1,Qt::transparent);
                QPainter shade(&texture);
                shade.setCompositionMode(QPainter::CompositionMode_DestinationIn);
                shade.fillRect(texture.rect(),mask);
            }
            const qreal softness=qBound(.0,(std::abs(middle-centerY)/height()-.07)*3.5,1.)*(1.-emphasis);
            p.setRenderHint(QPainter::SmoothPixmapTransform);
            p.setOpacity(fade*opacity*softness);
            p.drawImage(QRectF(0,0,width(),row.height),texture);
            if (softness>.995) { p.restore(); return; }
            p.setOpacity(fade*(1.-softness));
        }
    }
    if (line.text.isEmpty()) {
        const auto left = row.align==Qt::AlignHCenter ? width()*.5-18 : row.align==Qt::AlignRight ? width()-70 : 32;
        for (int k=0; k<3; ++k) {
            const double t = qBound(0.,3*lyric_fraction(now,line.start,line.end)-k,1.);
            const double radius = 4.0 + (look.animate && active ? std::sin(t*3.14159)*2.5 : 0.);
            p.setPen(Qt::NoPen);
            p.setBrush(white(.28+.7*t));
            p.drawEllipse(QPointF(left+18*k,row.height*.5),radius,radius);
        }
    } else if (active && look.words && !line.words.isEmpty()) {
        row.main.reveal(p,pos,line,now,look.animate);
    } else {
        QColor mode = white(opacity+(1.-opacity)*emphasis);
        if (look.theater && line.start>now && !manual && !hover) mode = alpha(QColor("#080c12"),.8);
        row.main.draw(p,pos,mode);
    }
    pos.ry() += row.main.height;
    if (row.phonetic.layout) {
        pos.ry() += 3;
        row.phonetic.draw(p,pos,white(.32+.42*emphasis));
        pos.ry() += row.phonetic.height;
    }
    if (row.translation.layout) {
        pos.ry() += 4;
        row.translation.draw(p,pos,white((look.theater?.50:.35)+.43*emphasis));
    }
    p.restore();
}

void Canvas::paintEvent(QPaintEvent *event)
{
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing|QPainter::TextAntialiasing);
    if (rows.empty()) {
        const int y = height()/2-19;
        if (height()>200) drawGlyph(p,"captions",QRectF(width()/2.-24,y-79,48,48),white(.74));
        p.setFont(textFont(width()<350?19:23,QFont::DemiBold));
        p.setPen(white(.92));
        const bool awaiting = play.mode()==Playback::Mode::Follow && play.identity().isEmpty();
        p.drawText(QRect(0,y-17,width(),37),Qt::AlignCenter,awaiting ? QStringLiteral("等待 Spotify 播放") : QStringLiteral("暂无匹配歌词"));
        p.setFont(textFont(docked?13:15));
        p.setPen(white(.64));
        p.drawText(QRect(7,y+28,width()-14,55),Qt::AlignHCenter|Qt::AlignTop|Qt::TextWordWrap,
                   awaiting ? QStringLiteral("播放后自动查找同名本地歌词") :
                              QStringLiteral("可手动搜索，或将本地歌词文件拖入窗口"));
        return;
    }
    const auto now = play.lyricPosition();
    const double margin = qMin(720., std::abs(endY - startY)+100.);
    const double top = event->rect().top() - centerY + offsetAt(qMax(0,focused)) - margin;
    auto first = std::lower_bound(rows.begin(),rows.end(),top,[](const auto &row, double value){
        return row->top + row->height < value;
    });
    for (auto it=first; it != rows.end(); ++it) {
        const int i = int(it-rows.begin());
        if ((*it)->hidden) continue;
        const auto box=rectFor(i);
        if (box.top() > event->rect().bottom()+margin) break;
        if (box.bottom() < event->rect().top()-12 || box.top()>event->rect().bottom()+12) continue;
        paintRow(p,i,box,now);
    }
}

int Canvas::indexUnder(const QPoint &pt) const
{
    const double y = pt.y() - centerY + offsetAt(qMax(focused,0));
    const double margin = qMin(720.,std::abs(endY - startY)+25.);
    auto first = std::lower_bound(rows.begin(),rows.end(),y-margin,[](const auto &r, double n){ return r->top + r->height < n; });
    for (auto it=first; it != rows.end(); ++it) {
        if ((*it)->top > y+margin) break;
        int i = int(it-rows.begin());
        if (!(*it)->hidden && rectFor(i).adjusted(0,-6,0,6).contains(pt)) return i;
    }
    return -1;
}

void Canvas::enterBrowse()
{
    if (!manual) { manual = true; emit browseChanged(true); }
    if (play.document().timed && play.playing()) resume.start();
}

void Canvas::showLine(int i)
{
    if (i<0 || i>=int(rows.size())) return;
    enterBrowse();
    scrollTo(rows[i]->middle(), false);
}

void Canvas::returnToSong()
{
    resume.stop();
    if (manual) { manual = false; emit browseChanged(false); }
    moveTo(play.currentLine(), false);
}

void Canvas::mousePressEvent(QMouseEvent *e)
{
    const int index = indexUnder(e->pos());
    if (e->button() == Qt::RightButton) { emit menuRequested(index,e->globalPosition().toPoint()); return; }
    if (e->button() != Qt::LeftButton) return;
    pressed = index;
    pressedAt = e->pos();
    origin = offsetAt(qMax(focused,0));
    dragging = false;
}

void Canvas::mouseMoveEvent(QMouseEvent *e)
{
    lastPointer = e->pos();
    if (e->buttons().testFlag(Qt::LeftButton) && !rows.empty() && (dragging || qAbs(e->pos().y()-pressedAt.y())>5)) {
        dragging = true;
        hovered = -1;
        setCursor(Qt::ClosedHandCursor);
        enterBrowse();
        scrollTo(origin+pressedAt.y()-e->pos().y(),true);
        return;
    }
    int next=indexUnder(e->pos());
    if (next != hovered) {
        hovered=next;
        if (next>=0 && play.document().timed) setToolTip(clockText(play.document().lines[next].start));
        else setToolTip({});
        update();
    }
    setCursor(next>=0 && play.canSeek() && play.document().timed ? Qt::PointingHandCursor : Qt::ArrowCursor);
}

void Canvas::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton) return;
    if (!rows.empty() && !dragging && pressed >= 0 && pressed == indexUnder(e->pos()) && play.canSeek()) {
        play.jumpTo(pressed);
    }
    pressed = -1;
    dragging = false;
    unsetCursor();
}
void Canvas::leaveEvent(QEvent *e) { hovered=-1; update(); QWidget::leaveEvent(e); }
void Canvas::wheelEvent(QWheelEvent *e)
{
    if (rows.empty()) return;
    if (e->modifiers().testFlag(Qt::ControlModifier)) {
        emit resizeLyrics(e->angleDelta().y()>0?2:-2);
        return;
    }
    const auto d = e->pixelDelta().isNull() ? e->angleDelta().y() / 120. * look.size*2.7 : e->pixelDelta().y();
    enterBrowse();
    scrollTo(endY-d,!e->pixelDelta().isNull());
    e->accept();
}
void Canvas::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_PageDown || e->key() == Qt::Key_PageUp) {
        enterBrowse();
        scrollTo(endY + (e->key()==Qt::Key_PageDown?1:-1)*height()*.7);
    } else if (e->key()==Qt::Key_Return || e->key()==Qt::Key_Escape) returnToSong();
    else QWidget::keyPressEvent(e);
}
} // namespace Lyrics
