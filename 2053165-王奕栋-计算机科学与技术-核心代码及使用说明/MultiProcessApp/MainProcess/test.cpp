#include <QApplication>
#include <QCamera>
#include <QCameraImageCapture>
#include <QScreen>
#include <QLabel>
#include <QVBoxLayout>
#include <QPushButton>
#include <QDebug>

class VideoEncoder {
public:
    QCamera *camera = nullptr;
    QCameraImageCapture *imageCapture = nullptr;
    bool isEncoding = true;

    void captureFrame() {
        if (!isEncoding) {
            return;
        }

        QImage image;

        // 优先使用摄像头，否则使用屏幕捕获
        if (camera && camera->state() == QCamera::ActiveState && imageCapture) {
            // 请求摄像头捕获
            imageCapture->capture();
            return; // 在onImageCaptured中处理
        } else {
            // 屏幕捕获
            QScreen *screen = QApplication::primaryScreen();
            if (screen) {
                QRect screenGeometry = screen->geometry();
                QPixmap pixmap = screen->grabWindow(0,
                    screenGeometry.width()/4, screenGeometry.height()/4,
                    screenGeometry.width()/2, screenGeometry.height()/2);
                image = pixmap.toImage();
            }
        }

        if (!image.isNull()) {
            processFrame(image);
        }
    }

    void processFrame(const QImage &image) {
        qDebug() << "Frame captured:" << image.size();
        // 在实际应用中，这里会进行编码处理
        // 在测试中，我们只是发出信号或更新UI
        emit frameProcessed(image);
    }

signals:
    void frameProcessed(const QImage &image);
};

class TestWindow : public QWidget {
    Q_OBJECT
public:
    TestWindow(QWidget *parent = nullptr) : QWidget(parent) {
        encoder = new VideoEncoder();

        // 初始化UI
        setupUI();

        // 尝试初始化摄像头
        setupCamera();

        // 连接信号
        connect(encoder, &VideoEncoder::frameProcessed, this, &TestWindow::showCapturedImage);
    }

private:
    void setupUI() {
        QVBoxLayout *layout = new QVBoxLayout(this);

        // 显示捕获结果的标签
        imageLabel = new QLabel("Captured image will appear here");
        imageLabel->setAlignment(Qt::AlignCenter);
        imageLabel->setMinimumSize(400, 300);
        imageLabel->setFrameStyle(QFrame::Box);

        // 捕获按钮
        QPushButton *captureBtn = new QPushButton("Capture Frame");
        connect(captureBtn, &QPushButton::clicked, this, [this]() {
            encoder->captureFrame();
        });

        // 切换捕获模式按钮
        QPushButton *toggleModeBtn = new QPushButton("Toggle Camera/Screen");
        connect(toggleModeBtn, &QPushButton::clicked, this, [this]() {
            if (encoder->camera) {
                encoder->camera->stop();
                encoder->camera = nullptr;
                qDebug() << "Switched to screen capture mode";
            } else {
                setupCamera();
            }
        });

        layout->addWidget(imageLabel);
        layout->addWidget(captureBtn);
        layout->addWidget(toggleModeBtn);

        setLayout(layout);
        setWindowTitle("VideoEncoder Test");
    }

    void setupCamera() {
        encoder->camera = new QCamera(this);
        encoder->imageCapture = new QCameraImageCapture(encoder->camera);

        connect(encoder->imageCapture, &QCameraImageCapture::imageCaptured,
                this, [this](int id, const QImage &image) {
                    Q_UNUSED(id);
                    encoder->processFrame(image);
                });

        encoder->camera->start();
        qDebug() << "Switched testto camera capture mode";
    }

    void showCapturedImage(const QImage &image) {
        QPixmap pixmap = QPixmap::fromImage(image);
        imageLabel->setPixmap(pixmap.scaled(imageLabel->size(), Qt::KeepAspectRatio));
    }

private:
    VideoEncoder *encoder;
    QLabel *imageLabel;
};

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);

    TestWindow window;
    window.resize(600, 500);
    window.show();

    return app.exec();
}

#include "main.moc"
