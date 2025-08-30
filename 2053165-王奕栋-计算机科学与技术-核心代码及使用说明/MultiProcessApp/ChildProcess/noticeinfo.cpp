#include "noticeinfo.h"
#include <QVBoxLayout>
#include <QLabel>

NoticeInfo::NoticeInfo(QWidget *parent) : QWidget(parent) {
    QLabel *infoLabel = new QLabel("乘客您好，本次列车为快车，车厢拥挤程度如下：", this);
    infoLabel->setStyleSheet("font-size: 18px; color: red;");

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addWidget(infoLabel);
    setLayout(layout);
}
