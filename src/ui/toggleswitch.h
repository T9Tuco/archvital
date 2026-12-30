#pragma once

#include <QAbstractButton>
#include <QPainter>
#include "stylesheet.h"

// small on/off slider
class ToggleSwitch : public QAbstractButton {
public:
    explicit ToggleSwitch(QWidget* parent = nullptr) : QAbstractButton(parent) {
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFixedSize(40, 20);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const double radius = Style::terminal() ? 0 : height() / 2.0;
        const QRectF track = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        p.setPen(QPen(isChecked() ? Style::accentColor() : Style::textSecColor(), 1));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(track, radius, radius);

        const QRectF knob(isChecked() ? width() - 17 : 3, 3, 14, 14);
        p.setPen(Qt::NoPen);
        p.setBrush(isChecked() ? Style::accentColor() : Style::textSecColor());
        p.drawRoundedRect(knob, Style::terminal() ? 0 : 7, Style::terminal() ? 0 : 7);
    }
};
