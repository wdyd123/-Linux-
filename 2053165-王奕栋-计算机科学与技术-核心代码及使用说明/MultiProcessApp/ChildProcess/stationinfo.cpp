#include "stationinfo.h"
#include <QHBoxLayout>
#include <QLabel>

StationInfo::StationInfo(QWidget *parent) : QWidget(parent) {
    QHBoxLayout *layout = new QHBoxLayout(this);

    for (int i = 1; i <= 8; ++i) {
        QLabel *stationLabel = new QLabel(QString::number(i) + "号站", this);

        if (i == 5) {
            stationLabel->setStyleSheet(
                "background-color: red; color: white; font-size: 14px; font-weight: bold; padding: 10px; border-radius: 5px;");
        } else if (i < 5) {
            stationLabel->setStyleSheet(
                "background-color: green; color: white; font-size: 14px; padding: 10px; border-radius: 5px;");
        } else {
            stationLabel->setStyleSheet(
                "background-color: blue; color: white; font-size: 14px; padding: 10px; border-radius: 5px;");
        }

        stationLabel->setAlignment(Qt::AlignCenter);
        layout->addWidget(stationLabel);
    }

    setLayout(layout);
}
