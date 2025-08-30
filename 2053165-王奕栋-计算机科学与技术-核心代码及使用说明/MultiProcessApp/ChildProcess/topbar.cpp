#include "topbar.h"

TopBar::TopBar(QWidget *parent) : QWidget(parent) {
    QLabel *dateLabel = new QLabel(QDate::currentDate().toString("yyyy年MM月dd日 dddd"), this);
    timeLabel = new QLabel(QTime::currentTime().toString("HH:mm:ss"), this);

    dateLabel->setStyleSheet("font-size: 20px; font-weight: bold; color: #333;");
    timeLabel->setStyleSheet("font-size: 20、px; font-weight: bold; color: #CC0000;");

    QHBoxLayout *layout = new QHBoxLayout(this);
    layout->addWidget(dateLabel);
    layout->addStretch();
    layout->addWidget(timeLabel);
    setLayout(layout);

    QTimer *timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &TopBar::updateTime);
    timer->start(1000);
}

void TopBar::updateTime() {
    timeLabel->setText(QTime::currentTime().toString("HH:mm:ss"));
}
