#include "../browser-client.hpp"
#include "browser-panel.hpp"

#include <chrono>
#include <thread>

#include <obs-module.h>
#include <util/base.h>

#include <QImage>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QTimer>
#include <QWheelEvent>

#include <memory>

namespace
{

    constexpr int kTickIntervalMs = 1000 / 30;

    int32_t QtButtonToServo(Qt::MouseButton button)
    {
        switch (button)
        {
            case Qt::LeftButton:
                return 0;
            case Qt::MiddleButton:
                return 1;
            case Qt::RightButton:
                return 2;
            default:
                return -1;
        }
    }

    const char* QtKeyToDomKeyName(int qt_key)
    {
        switch (qt_key)
        {
            case Qt::Key_Return:
            case Qt::Key_Enter:
                return "Enter";
            case Qt::Key_Backspace:
                return "Backspace";
            case Qt::Key_Tab:
                return "Tab";
            case Qt::Key_Escape:
                return "Escape";
            case Qt::Key_Delete:
                return "Delete";
            case Qt::Key_Left:
                return "ArrowLeft";
            case Qt::Key_Right:
                return "ArrowRight";
            case Qt::Key_Up:
                return "ArrowUp";
            case Qt::Key_Down:
                return "ArrowDown";
            case Qt::Key_Home:
                return "Home";
            case Qt::Key_End:
                return "End";
            case Qt::Key_PageUp:
                return "PageUp";
            case Qt::Key_PageDown:
                return "PageDown";
            case Qt::Key_Shift:
                return "Shift";
            case Qt::Key_Control:
                return "Control";
            case Qt::Key_Alt:
                return "Alt";
            case Qt::Key_Meta:
                return "Meta";
            case Qt::Key_CapsLock:
                return "CapsLock";
            default:
                return nullptr;
        }
    }

    uint32_t QtModifiersToServo(Qt::KeyboardModifiers mods)
    {
        uint32_t out = 0;
        if (mods & Qt::ShiftModifier)
            out |= 0x1;
        if (mods & Qt::ControlModifier)
            out |= 0x2;
        if (mods & Qt::AltModifier)
            out |= 0x4;
        if (mods & Qt::MetaModifier)
            out |= 0x8;
        return out;
    }

}  // namespace

class ServoCookieManager : public QCefCookieManager
{
public:
    bool DeleteCookies(const std::string&, const std::string&) override
    {
        blog(LOG_WARNING,
             "[obs-browser] DeleteCookies() is a no-op on the Servo backend "
             "(no embedder-facing cookie API upstream yet)");
        return false;
    }

    bool SetStoragePath(const std::string&, bool) override
    {
        return false;
    }

    bool FlushStore() override
    {
        return false;
    }

    void CheckForCookie(const std::string&, const std::string&, cookie_exists_cb callback) override
    {
        callback(false);
    }
};

class ServoCefWidget : public QCefWidget
{
public:
    ServoCefWidget(QWidget* parent, const std::string& url)
        : QCefWidget(parent)
    {
        setAttribute(Qt::WA_OpaquePaintEvent);
        setFocusPolicy(Qt::StrongFocus);
        setMouseTracking(true);

        const qreal dpr = devicePixelRatioF();
        const uint32_t w = std::max(1, static_cast<int>(width() * dpr));
        const uint32_t h = std::max(1, static_cast<int>(height() * dpr));

        client_ = std::make_unique<BrowserClient>(w, h, url);
        client_->SetTitleChangedCallback(
            [this](const std::string& title) { emit titleChanged(QString::fromStdString(title)); });
        client_->SetUrlChangedCallback(
            [this](const std::string& url) { emit urlChanged(QString::fromStdString(url)); });

        timer_.setInterval(kTickIntervalMs);
        connect(&timer_, &QTimer::timeout, this, &ServoCefWidget::OnTick);
        timer_.start();
    }

    ~ServoCefWidget() override
    {
        timer_.stop();
    }

    void setURL(const std::string& url) override
    {
        if (client_)
            client_->LoadUrl(url);
    }

    void setStartupScript(const std::string& script) override
    {
        startup_script_ = script;
    }

    void allowAllPopups(bool /*allow*/) override {}

    void closeBrowser() override
    {
        timer_.stop();
        client_.reset();
    }

    void reloadPage() override
    {
        if (client_)
            client_->Reload();
    }

    bool zoomPage(int /*direction*/) override
    {
        return false;
    }

    void executeJavaScript(const std::string& script) override
    {
        if (client_)
            client_->ExecuteJavaScript(script);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        if (!client_ || !client_->IsValid())
            return;

        QImage image(client_->PixelBuffer(),
                     static_cast<int>(client_->Width()),
                     static_cast<int>(client_->Height()),
                     QImage::Format_RGBA8888);
        image.setDevicePixelRatio(devicePixelRatioF());

        QPainter painter(this);
        painter.drawImage(QPoint(0, 0), image);
    }

    void resizeEvent(QResizeEvent* event) override
    {
        QWidget::resizeEvent(event);
        if (!client_)
            return;
        const qreal dpr = devicePixelRatioF();
        const uint32_t w = std::max(1, static_cast<int>(width() * dpr));
        const uint32_t h = std::max(1, static_cast<int>(height() * dpr));
        client_->Resize(w, h);
    }

    void showEvent(QShowEvent* event) override
    {
        QWidget::showEvent(event);
        if (client_)
            client_->SetVisible(true);
        if (!startup_script_executed_ && client_)
        {
            client_->ExecuteJavaScript(startup_script_);
            startup_script_executed_ = true;
        }
    }

    void hideEvent(QHideEvent* event) override
    {
        QWidget::hideEvent(event);
        if (client_)
            client_->SetVisible(false);
    }

    void focusInEvent(QFocusEvent* event) override
    {
        QWidget::focusInEvent(event);
        if (client_)
            client_->SetFocused(true);
    }

    void focusOutEvent(QFocusEvent* event) override
    {
        QWidget::focusOutEvent(event);
        if (client_)
            client_->SetFocused(false);
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (client_)
        {
            const qreal dpr = devicePixelRatioF();
            client_->SendMouseMove(static_cast<float>(event->position().x() * dpr),
                                   static_cast<float>(event->position().y() * dpr));
        }
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        HandleMouseButton(event, true);
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        HandleMouseButton(event, false);
    }

    void wheelEvent(QWheelEvent* event) override
    {
        if (client_)
        {
            const qreal dpr = devicePixelRatioF();
            const QPointF pos = event->position() * dpr;
            client_->SendWheel(static_cast<float>(pos.x()),
                               static_cast<float>(pos.y()),
                               event->angleDelta().x() / 8.0 * (76.0 / 15.0),
                               event->angleDelta().y() / 8.0 * (76.0 / 15.0));
        }
        event->accept();
    }

    void keyPressEvent(QKeyEvent* event) override
    {
        HandleKey(event, true);
    }

    void keyReleaseEvent(QKeyEvent* event) override
    {
        HandleKey(event, false);
    }

private:
    void HandleMouseButton(QMouseEvent* event, bool is_down)
    {
        const int32_t button = QtButtonToServo(event->button());
        if (button < 0 || !client_)
            return;
        if (!hasFocus())
            setFocus(Qt::MouseFocusReason);
        const qreal dpr = devicePixelRatioF();
        client_->SendMouseButton(static_cast<float>(event->position().x() * dpr),
                                 static_cast<float>(event->position().y() * dpr),
                                 button,
                                 is_down);
    }

    void HandleKey(QKeyEvent* event, bool is_down)
    {
        if (!client_)
            return;
        const uint32_t modifiers = QtModifiersToServo(event->modifiers());
        const char* named = QtKeyToDomKeyName(event->key());
        const QByteArray text = event->text().toUtf8();

        std::string key_str;
        if (named)
        {
            key_str = named;
        }
        else if (!text.isEmpty())
        {
            key_str = text.constData();
        }
        else
        {
            return;
        }

        client_->SendKey(is_down, key_str.c_str(), nullptr, modifiers, event->isAutoRepeat());
    }

    void OnTick()
    {
        if (client_ && client_->Tick())
            update();
    }

    std::unique_ptr<BrowserClient> client_;
    QTimer timer_;
    std::string startup_script_;
    bool startup_script_executed_ = false;
};

class ServoCef : public QCef
{
public:
    bool init_browser() override
    {
        return obs_browser_servo_ready();
    }

    bool initialized() override
    {
        return obs_browser_servo_ready();
    }

    bool wait_for_browser_init() override
    {
        for (int i = 0; i < 100 && !obs_browser_servo_ready(); ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        return obs_browser_servo_ready();
    }

    QCefWidget* create_widget(QWidget* parent, const std::string& url, QCefCookieManager*) override
    {
        return new ServoCefWidget(parent, url);
    }

    QCefCookieManager* create_cookie_manager(const std::string&, bool) override
    {
        return new ServoCookieManager();
    }

    BPtr<char> get_cookie_path(const std::string&) override
    {
        return BPtr<char>(nullptr);
    }

    void add_popup_whitelist_url(const std::string&, QObject*) override {}

    void add_force_popup_url(const std::string&, QObject*) override {}
};

extern "C" EXPORT QCef* obs_browser_create_qcef(void)
{
    return new ServoCef();
}

extern "C" EXPORT int obs_browser_qcef_version_export(void)
{
    return 3;
}
