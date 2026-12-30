#pragma once

#include <QAbstractButton>
#include <QFocusEvent>
#include <QPainter>
#include "stylesheet.h"

// small on/off slider
class ToggleSwitch : public QAbstractButton {
public:
    explicit ToggleSwitch(QWidget* parent = nullptr) : QAbstractButton(parent) {
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        setFixedSize(46, 26); // 40x20 switch plus room for the focus ring
    }

protected:
    // ring only for keyboard focus, not for focus handed out at startup
    void focusInEvent(QFocusEvent* e) override {
        const auto r = e->reason();
        if (r != Qt::ActiveWindowFocusReason && r != Qt::PopupFocusReason)
            setProperty("keyFocus", r == Qt::TabFocusReason || r == Qt::BacktabFocusReason
                                        || r == Qt::ShortcutFocusReason);
        QAbstractButton::focusInEvent(e);
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (hasFocus() && property("keyFocus").toBool()) {
            const double ring = Style::terminal() ? 0 : height() / 2.0;
            p.setPen(QPen(Style::textPriColor(), 1));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), ring, ring);
        }
        p.translate(3, 3);
        const int w = 40, h = 20;
        const double radius = Style::terminal() ? 0 : h / 2.0;
        const QRectF track = QRectF(0, 0, w, h).adjusted(0.5, 0.5, -0.5, -0.5);
        p.setPen(QPen(isChecked() ? Style::accentColor() : Style::textSecColor(), 1));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(track, radius, radius);

        const QRectF knob(isChecked() ? w - 17 : 3, 3, 14, 14);
        p.setPen(Qt::NoPen);
        p.setBrush(isChecked() ? Style::accentColor() : Style::textSecColor());
        p.drawRoundedRect(knob, Style::terminal() ? 0 : 7, Style::terminal() ? 0 : 7);
    }
};
