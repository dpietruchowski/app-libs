#include "keyboardinsetprovider.h"

#include <QGuiApplication>
#include <QInputMethod>
#include <QScreen>
#include <QTimer>

#ifdef Q_OS_ANDROID
#include <QFuture>
#include <QInputMethod>
#include <QJniObject>
#include <jni.h>

namespace
{
KeyboardInsetProvider* g_instance = nullptr;

bool usesNativeImeInset()
{
    return QJniObject::getStaticField<jint>("android/os/Build$VERSION", "SDK_INT") >= 30;
}

QFuture<QVariant> readImeInsetPx()
{
    return QNativeInterface::QAndroidApplication::runOnAndroidMainThread([]() -> QVariant {
        QJniObject activity = QNativeInterface::QAndroidApplication::context();
        if (!activity.isValid())
        {
            return 0;
        }
        QJniObject window = activity.callObjectMethod("getWindow", "()Landroid/view/Window;");
        QJniObject decor = window.isValid()
            ? window.callObjectMethod("getDecorView", "()Landroid/view/View;")
            : QJniObject();
        if (!decor.isValid())
        {
            return 0;
        }
        QJniObject insets =
            decor.callObjectMethod("getRootWindowInsets", "()Landroid/view/WindowInsets;");
        if (!insets.isValid())
        {
            return 0;
        }
        const jint imeType =
            QJniObject::callStaticMethod<jint>("android/view/WindowInsets$Type", "ime", "()I");
        QJniObject imeInsets =
            insets.callObjectMethod("getInsets", "(I)Landroid/graphics/Insets;", imeType);
        if (!imeInsets.isValid())
        {
            return 0;
        }
        const jint imeBottom = imeInsets.getField<jint>("bottom");

        const jint navType = QJniObject::callStaticMethod<jint>("android/view/WindowInsets$Type",
                                                                "navigationBars", "()I");
        QJniObject navInsets =
            insets.callObjectMethod("getInsets", "(I)Landroid/graphics/Insets;", navType);
        const jint navBottom = navInsets.isValid() ? navInsets.getField<jint>("bottom") : 0;

        return imeBottom > navBottom ? imeBottom - navBottom : 0;
    });
}
}

extern "C" JNIEXPORT void JNICALL Java_com_fillin_app_KeyboardHeightProvider_onKeyboardHeight(
    JNIEnv*, jclass, jint px)
{
    KeyboardInsetProvider* instance = g_instance;
    if (!instance)
    {
        return;
    }
    QMetaObject::invokeMethod(
        instance, [instance, px] { instance->setBottomFromPx(px); }, Qt::QueuedConnection);
}
#endif

KeyboardInsetProvider::KeyboardInsetProvider(QObject* parent)
    : QObject(parent)
{
#ifdef Q_OS_ANDROID
    g_instance = this;

    if (usesNativeImeInset())
    {
        m_imeDebounce = new QTimer(this);
        m_imeDebounce->setSingleShot(true);
        m_imeDebounce->setInterval(16);
        connect(m_imeDebounce, &QTimer::timeout, this, &KeyboardInsetProvider::refreshImeInset);

        QInputMethod* inputMethod = QGuiApplication::inputMethod();
        connect(inputMethod, &QInputMethod::visibleChanged, m_imeDebounce,
                qOverload<>(&QTimer::start));
        connect(inputMethod, &QInputMethod::animatingChanged, m_imeDebounce,
                qOverload<>(&QTimer::start));
        connect(inputMethod, &QInputMethod::keyboardRectangleChanged, m_imeDebounce,
                qOverload<>(&QTimer::start));
    }
    else
    {
        QNativeInterface::QAndroidApplication::runOnAndroidMainThread([] {
            QJniObject activity = QNativeInterface::QAndroidApplication::context();
            QJniObject::callStaticMethod<void>("com/fillin/app/KeyboardHeightProvider", "install",
                                               "(Landroid/app/Activity;)V", activity.object());
            return QVariant();
        });
    }
#endif
}

KeyboardInsetProvider::~KeyboardInsetProvider()
{
#ifdef Q_OS_ANDROID
    g_instance = nullptr;
#endif
}

bool KeyboardInsetProvider::softKeyboard() const
{
#ifdef Q_OS_ANDROID
    return true;
#else
    return false;
#endif
}

void KeyboardInsetProvider::refreshImeInset()
{
#ifdef Q_OS_ANDROID
    readImeInsetPx().then(this, [this](const QVariant& px) { setBottomFromPx(px.toInt()); });
#endif
}

void KeyboardInsetProvider::setBottomFromPx(int px)
{
    QScreen* screen = QGuiApplication::primaryScreen();
    const qreal dpr = screen ? screen->devicePixelRatio() : 1.0;
    setBottom(qRound(px / dpr));
}

void KeyboardInsetProvider::setBottom(int bottom)
{
    if (bottom > 0 && !QGuiApplication::inputMethod()->isAnimating())
    {
        setRememberedHeight(bottom);
    }

    if (m_bottom == bottom)
    {
        return;
    }

    m_bottom = bottom;
    emit bottomChanged();
}

void KeyboardInsetProvider::setRememberedHeight(int height)
{
    if (m_rememberedHeight == height)
    {
        return;
    }

    m_rememberedHeight = height;
    emit rememberedHeightChanged();
}
