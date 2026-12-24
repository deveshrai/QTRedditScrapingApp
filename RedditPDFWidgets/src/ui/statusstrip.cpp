#include "statusstrip.h"
#include "appcontroller.h"

#include <QHBoxLayout>
#include <QPainter>
#include <QVariantAnimation>

StatusStrip::StatusStrip(AppController *app, QWidget *parent)
    : Panel(parent), m_app(app), m_status(new ElideLabel), m_cancel(new Button(tr("Cancel"))),
      m_activity(new Button(tr("Activity"), Icons::activity)), m_wait(new QVariantAnimation(this))
{
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    setMinimumHeight(44);
    auto row = new QHBoxLayout(this);
    row->setContentsMargins(16, 7, 8, 5);
    row->setSpacing(8);
    row->addWidget(m_status, 1);
    row->addWidget(m_cancel);
    row->addWidget(m_activity);
    m_status->setTextFormat(Qt::PlainText);

    m_wait->setDuration(1200);
    m_wait->setLoopCount(-1);
    m_wait->setStartValue(-0.3);
    m_wait->setEndValue(1.0);
    connect(m_wait, &QVariantAnimation::valueChanged, this, [this] { update(0, 0, width(), 3); });
    connect(m_cancel, &Button::clicked, app, &AppController::cancel);
    connect(m_activity, &Button::clicked, this, &StatusStrip::activityRequested);
    connect(app, &AppController::stateChanged, this, &StatusStrip::sync);
    sync();
}

void StatusStrip::setActivityButton(bool shown) { m_activity->setVisible(shown); }

void StatusStrip::sync()
{
    m_status->setText(m_app->status());
    m_status->setForegroundRole(m_app->failed() ? QPalette::BrightText : QPalette::WindowText);
    m_cancel->setVisible(m_app->busy());
    const int saved = m_app->saved()->count();
    m_activity->setText(saved ? tr("Activity · %1").arg(saved) : tr("Activity"));
    const bool waiting = m_app->busy() && m_app->indeterminate();
    if (waiting != (m_wait->state() == QAbstractAnimation::Running))
        waiting ? m_wait->start() : m_wait->stop();
    update();
}

void StatusStrip::paintEvent(QPaintEvent *event)
{
    Panel::paintEvent(event);
    if (!m_app->busy())
        return;
    QPainter p(this);
    p.fillRect(0, 0, width(), 3, theme().soft);
    if (m_app->indeterminate())
        p.fillRect(QRectF(m_wait->currentValue().toReal() * width(), 0, 0.3 * width(), 3), theme().accent);
    else
        p.fillRect(QRectF(0, 0, m_app->progress() * width(), 3), theme().accent);
}
