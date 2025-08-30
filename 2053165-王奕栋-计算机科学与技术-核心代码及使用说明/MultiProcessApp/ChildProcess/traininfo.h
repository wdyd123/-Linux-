#ifndef TRAININFO_H
#define TRAININFO_H

#include <QFrame>
#include <QLabel>
#include <QVBoxLayout>

class TrainInfo : public QFrame {  // 修改继承关系
    Q_OBJECT
public:
    explicit TrainInfo(const QString &title, const QString &destination, const QString &time, QWidget *parent = nullptr);
};

#endif // TRAININFO_H
