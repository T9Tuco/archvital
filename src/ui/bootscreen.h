#pragma once

#include <QDate>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QPainter>
#include <QTimer>
#include <QWidget>
#include <algorithm>
#include "stylesheet.h"

// terminal style loading screen that covers the window on startup
// any key or click skips it
class BootScreen : public QWidget {
public:
    explicit BootScreen(QWidget* parent) : QWidget(parent) {
        setFocusPolicy(Qt::StrongFocus);
        m_clock.start();
        connect(&m_timer, &QTimer::timeout, this, [this]{
            if (m_clock.elapsed() >= DURATION_MS + HOLD_MS) finish();
            else update();
        });
        m_timer.start(16);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(rect(), Style::bgColor());

        const int pct = static_cast<int>(
            std::min<qint64>(100, m_clock.elapsed() * 100 / DURATION_MS));
        const char* step = pct < 25 ? "READING /proc"
                         : pct < 50 ? "PROBING SENSORS"
                         : pct < 80 ? "MOUNTING VIEWS"
                                    : "READY";

        const QRect box(width() / 2 - 163, height() / 2 - 17, 326, 34);
        QFont font("JetBrainsMono Nerd Font");
        font.setPixelSize(13);
        p.setFont(font);

        p.setPen(Style::textPriColor());
        p.drawText(box.left(), box.top() - 10, step);
        p.drawRect(box.adjusted(0, 0, -1, -1));

        const int filled = pct * SEGMENTS / 100;
        for (int i = 0; i < filled; i++)
            p.fillRect(box.left() + 4 + i * 16, box.top() + 4, 12, box.height() - 8,
                       Style::textPriColor());

        p.drawText(QRect(box.left(), box.bottom() + 8, box.width(), 18),
                   Qt::AlignCenter, QString("%1% COMPLETE").arg(pct));
        p.setPen(Style::textSecColor());
        p.drawText(QRect(box.left(), box.bottom() + 52, box.width(), 40), Qt::AlignCenter,
                   QString("ARCHVITAL V" APP_VERSION "\nT9TUCO %1")
                       .arg(QDate::currentDate().year()));
    }

    void keyPressEvent(QKeyEvent*) override { finish(); }
    void mousePressEvent(QMouseEvent*) override { finish(); }

private:
    void finish() {
        m_timer.stop();
        hide();
        deleteLater();
    }

    static constexpr int SEGMENTS    = 20;
    static constexpr int DURATION_MS = 1400;
    static constexpr int HOLD_MS     = 250;

    QTimer        m_timer;
    QElapsedTimer m_clock;
};
