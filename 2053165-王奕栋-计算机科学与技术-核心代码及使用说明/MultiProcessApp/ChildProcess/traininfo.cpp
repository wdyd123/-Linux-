#include "traininfo.h"
#include <QVBoxLayout>
#include <QLabel>
#include <QFrame>

TrainInfo::TrainInfo(const QString &title, const QString &destination, const QString &time, QWidget *parent)
    : QFrame(parent) {  // 修改为继承 QFrame
    QLabel *titleLabel = new QLabel(title, this);
    QLabel *destinationLabel = new QLabel(destination, this);
    QLabel *timeLabel = new QLabel(time, this);

    titleLabel->setStyleSheet("font-size: 20px; font-weight: bold; color: #333;");
    destinationLabel->setStyleSheet("font-size: 40px; font-weight: bold; color: #D33F3F;");
    timeLabel->setStyleSheet("font-size: 18px; color: #333;");

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addWidget(titleLabel);
    layout->addWidget(destinationLabel);
    layout->addWidget(timeLabel);

    setLayout(layout);

    // 设置整体样式（独立卡片风格）
    setStyleSheet("background-color: #FFD6D6; border: 1px solid #FFB3B3; border-radius: 10px; padding: 15px;");
}
