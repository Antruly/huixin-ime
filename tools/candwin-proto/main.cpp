// 自绘候选窗最小原型：假数据、无边框、只打选择日志。
// 不接 fcitx5，不安装，不进主构建。

#include <QApplication>
#include <QByteArray>
#include <QColor>
#include <QFont>
#include <QKeyEvent>
#include <QPainter>
#include <QRect>
#include <QString>
#include <QWidget>

#include <cstdio>
#include <cstring>
#include <vector>

namespace {

struct Candidate {
    QString text;
    QString mark;
};

constexpr int kPad = 10;
constexpr int kRowHeight = 38;
constexpr int kRadius = 10;

class CandidateWindow : public QWidget {
public:
    explicit CandidateWindow(QWidget *parent = nullptr) : QWidget(parent) {
        // 与 tools/panel/panel.cpp 的窗口标志一致：无边框、工具窗、置顶、不抢焦点。
        setWindowFlags(Qt::FramelessWindowHint | Qt::Tool |
                       Qt::WindowStaysOnTopHint |
                       Qt::WindowDoesNotAcceptFocus);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_X11DoNotAcceptFocus, true);
        setAttribute(Qt::WA_TranslucentBackground);
        setFocusPolicy(Qt::NoFocus);
        setWindowTitle(QStringLiteral("会心候选窗原型"));
        setCandidates({
            {QStringLiteral("你好"), QStringLiteral("常用")},
            {QStringLiteral("拟好"), QStringLiteral("修正")},
            {QStringLiteral("你好吗"), QStringLiteral("备用")},
        });
    }

    void setCandidates(std::vector<Candidate> candidates) {
        candidates_ = std::move(candidates);
        cursor_ = candidates_.empty() ? -1 : 0;
        setFixedSize(420, kPad * 2 + kRowHeight *
                                      static_cast<int>(candidates_.size()));
        update();
    }

    int cursorIndex() const { return cursor_; }

    int candidateCount() const { return static_cast<int>(candidates_.size()); }

    // 真实按键与 --self-check 共用这一个入口。
    bool handleKey(QKeyEvent *event) {
        if (!event || candidates_.empty()) {
            return false;
        }
        const int key = event->key();
        if (key == Qt::Key_Up) {
            if (cursor_ > 0) {
                --cursor_;
                std::printf("cursor index=%d key=Up\n", cursor_);
                std::fflush(stdout);
                update();
            }
            return true;
        }
        if (key == Qt::Key_Down) {
            if (cursor_ + 1 < static_cast<int>(candidates_.size())) {
                ++cursor_;
                std::printf("cursor index=%d key=Down\n", cursor_);
                std::fflush(stdout);
                update();
            }
            return true;
        }
        if (key >= Qt::Key_1 && key <= Qt::Key_9) {
            const int index = key - Qt::Key_1;
            if (index < static_cast<int>(candidates_.size())) {
                select(index, key);
                return true;
            }
        }
        return false;
    }

    // 候选窗相对光标矩形与屏幕可用区域的摆位：优先在下方，放不下翻到上方，
    // 最后夹在屏幕内。多屏时调用方传入光标所在屏的 availableGeometry。
    void placeNear(const QRect &cursorRect, const QRect &available) {
        int x = cursorRect.left();
        int y = cursorRect.bottom() + 4;
        if (y + height() > available.bottom()) {
            y = cursorRect.top() - height() - 4;
        }
        x = qBound(available.left(), x, available.right() - width());
        y = qBound(available.top(), y, available.bottom() - height());
        move(x, y);
    }

protected:
    void keyPressEvent(QKeyEvent *event) override {
        if (!handleKey(event)) {
            QWidget::keyPressEvent(event);
        }
    }

    void paintEvent(QPaintEvent * /*event*/) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(32, 32, 36, 235));
        painter.drawRoundedRect(rect().adjusted(1, 1, -1, -1), kRadius, kRadius);

        QFont font = painter.font();
        font.setPixelSize(16);
        painter.setFont(font);
        const QFontMetrics metrics(font);

        for (int i = 0; i < static_cast<int>(candidates_.size()); ++i) {
            const QRect row(4, kPad + i * kRowHeight, width() - 8,
                            kRowHeight - 4);
            const bool selected = i == cursor_;
            if (selected) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(QColor(72, 110, 200, 230));
                painter.drawRoundedRect(row, 8, 8);
            }

            painter.setPen(selected ? QColor(255, 255, 255)
                                    : QColor(225, 225, 230));
            const QString number = QStringLiteral("%1.").arg(i + 1);
            painter.drawText(QRect(row.left() + 10, row.top(),
                                   32, row.height()),
                             Qt::AlignVCenter | Qt::AlignLeft, number);

            const int markWidth =
                metrics.horizontalAdvance(candidates_[i].mark) + 16;
            const int markX = row.right() - markWidth - 8;
            const QRect textRect(row.left() + 44, row.top(),
                                 markX - row.left() - 52, row.height());
            painter.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft,
                             metrics.elidedText(candidates_[i].text,
                                                Qt::ElideRight,
                                                textRect.width()));

            const QRect markRect(markX, row.top() + 7, markWidth,
                                 row.height() - 14);
            painter.setPen(Qt::NoPen);
            painter.setBrush(selected ? QColor(255, 255, 255, 60)
                                      : QColor(255, 255, 255, 28));
            painter.drawRoundedRect(markRect, 7, 7);
            painter.setPen(selected ? QColor(255, 255, 255)
                                    : QColor(190, 190, 200));
            painter.drawText(markRect, Qt::AlignCenter, candidates_[i].mark);
        }
    }

private:
    void select(int index, int key) {
        cursor_ = index;
        const QByteArray text = candidates_[index].text.toUtf8();
        const QByteArray mark = candidates_[index].mark.toUtf8();
        const char digit = static_cast<char>('1' + (key - Qt::Key_1));
        std::printf("select index=%d key=%c text=%s mark=%s\n", index, digit,
                    text.constData(), mark.constData());
        std::fflush(stdout);
        update();
    }

    std::vector<Candidate> candidates_;
    int cursor_ = -1;
};

int runSelfCheck(QApplication &app) {
    CandidateWindow window;
    window.show();
    app.processEvents();
    std::printf("self-check candidates=%d\n", window.candidateCount());

    const int keys[] = {Qt::Key_Down, Qt::Key_Up, Qt::Key_1, Qt::Key_2,
                        Qt::Key_3};
    int selections = 0;
    for (const int key : keys) {
        QKeyEvent event(QEvent::KeyPress, key, Qt::NoModifier);
        const bool handled = window.handleKey(&event);
        if (!handled) {
            std::fprintf(stderr, "self-check: key %d not handled\n", key);
            return 1;
        }
        // 前后两次 Down/Up 回到 0，随后三个数字键各产生一次选择日志。
        if (key >= Qt::Key_1 && key <= Qt::Key_3) {
            ++selections;
        }
    }
    app.processEvents();
    if (selections != 3 || window.cursorIndex() != 2) {
        std::fprintf(stderr, "self-check: selections=%d cursor=%d\n",
                     selections, window.cursorIndex());
        return 1;
    }
    std::printf("self-check ok selections=%d\n", selections);
    return 0;
}

} // namespace

int main(int argc, char *argv[]) {
    bool selfCheck = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--self-check") == 0) {
            selfCheck = true;
        } else if (std::strcmp(argv[i], "--help") == 0) {
            std::printf("用法: candwin-proto [--self-check]\n");
            return 0;
        } else {
            std::fprintf(stderr, "未知参数: %s\n", argv[i]);
            return 2;
        }
    }

    // 真实运行时沿用工具条的做法：X11 / XWayland 下才能 move() 与置顶。
    // --self-check 不设，交给调用方的 QT_QPA_PLATFORM（offscreen）。
    if (!selfCheck && qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM") &&
        !qEnvironmentVariableIsEmpty("DISPLAY")) {
        qputenv("QT_QPA_PLATFORM", "xcb");
    }

    QApplication app(argc, argv);
    if (selfCheck) {
        return runSelfCheck(app);
    }

    CandidateWindow window;
    window.show();
    return app.exec();
}
