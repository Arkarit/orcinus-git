/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "panelsection.h"

#include "state.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QSplitter>
#include <QStyleOptionToolButton>
#include <QToolButton>
#include <QVBoxLayout>

namespace
{
/// Shortens its text when it paints. Setting a shortened text would start a new layout with each
/// step while a border is dragged.
class ElidedLabel : public QLabel
{
public:
    using QLabel::QLabel;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setPen(palette().color(foregroundRole()));
        painter.drawText(rect(), int(alignment()), fontMetrics().elidedText(text(), Qt::ElideMiddle, width()));
    }
};

/// The arrow says whether the section is open; the button must not look pressed all the time.
class HeaderButton : public QToolButton
{
public:
    using QToolButton::QToolButton;

protected:
    void initStyleOption(QStyleOptionToolButton *option) const override
    {
        QToolButton::initStyleOption(option);
        option->state.setFlag(QStyle::State_On, false);
        if (!isDown()) {
            option->state.setFlag(QStyle::State_Sunken, false);
        }
    }
};
}

PanelSection::PanelSection(const QString &name, const QString &title, QWidget *content, int height, bool openByDefault, QWidget *parent)
    : QWidget(parent)
    , m_name(name)
    , m_button(new HeaderButton)
    , m_note(new ElidedLabel)
    , m_content(content)
{
    auto *header = new QWidget;
    header->setAutoFillBackground(true);
    header->setBackgroundRole(QPalette::Button);
    auto *headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(0, 0, 8, 0);
    m_button->setObjectName(name);
    m_button->setText(title);
    m_button->setAutoRaise(true);
    m_button->setCheckable(true);
    m_button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    QFont bold = m_button->font();
    bold.setBold(true);
    m_button->setFont(bold);
    headerLayout->addWidget(m_button);
    m_note->setObjectName(name + QStringLiteral("Note"));
    m_note->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_note->setForegroundRole(QPalette::PlaceholderText);
    m_note->setTextFormat(Qt::PlainText);
    // A long note must not make the panel wide.
    m_note->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    headerLayout->addWidget(m_note, 1);
    for (QWidget *widget : {header, static_cast<QWidget *>(m_note)}) {
        widget->installEventFilter(this); // all of the header can be clicked
    }

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(header);
    layout->addWidget(content, 1);

    const KConfigGroup state = stateGroup(QStringLiteral("Panel"));
    m_openHeight = state.readEntry(name + QStringLiteral("Height"), height);
    m_button->setChecked(state.readEntry(name + QStringLiteral("Open"), openByDefault));
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(500);
    connect(&m_saveTimer, &QTimer::timeout, this, &PanelSection::save);
    apply();
    connect(m_button, &QToolButton::toggled, this, [this](bool open) {
        stateGroup(QStringLiteral("Panel")).writeEntry(m_name + QStringLiteral("Open"), open);
        apply();
        Q_EMIT toggled(open);
    });
}

PanelSection::~PanelSection()
{
    if (m_saveTimer.isActive()) {
        save();
    }
}

bool PanelSection::isOpen() const
{
    return m_button->isChecked();
}

bool PanelSection::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::MouseButtonPress && static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) {
        m_button->toggle();
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

void PanelSection::setOpen(bool open)
{
    m_button->setChecked(open);
}

void PanelSection::setNote(const QString &note)
{
    if (note != m_note->text()) {
        m_note->setText(note);
        m_note->setToolTip(note);
    }
}

QSplitter *PanelSection::splitter() const
{
    auto *splitter = qobject_cast<QSplitter *>(parentWidget());
    return splitter && splitter->orientation() == Qt::Vertical ? splitter : nullptr;
}

void PanelSection::rememberHeight()
{
    if (isOpen() && splitter() && height() != m_openHeight) {
        m_openHeight = height();
        m_saveTimer.start(); // not for each step while a border is dragged
    }
}

void PanelSection::save()
{
    m_saveTimer.stop();
    stateGroup(QStringLiteral("Panel")).writeEntry(m_name + QStringLiteral("Height"), m_openHeight);
}

void PanelSection::apply()
{
    const bool open = isOpen();
    m_button->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
    m_content->setVisible(open);
    setSizePolicy(QSizePolicy::Preferred, open ? QSizePolicy::Preferred : QSizePolicy::Fixed);
    setMaximumHeight(open ? QWIDGETSIZE_MAX : layout()->itemAt(0)->widget()->sizeHint().height());
    restoreHeight();
}

void PanelSection::restoreHeight()
{
    QSplitter *parent = splitter();
    const int index = parent ? parent->indexOf(this) : -1;
    if (index <= 0) {
        return;
    }
    // The splitter does not do this by itself: it would keep the room of a collapsed section empty,
    // and a border would not move until it has crossed that room.
    const int wanted = isOpen() ? m_openHeight : maximumHeight();
    QList<int> sizes = parent->sizes();
    const int difference = wanted - sizes.at(index);
    sizes[index] = wanted;
    // The first part gets the room or gives it: the files.
    sizes[0] = qMax(0, sizes.at(0) - difference);
    parent->setSizes(sizes);
}

#include "moc_panelsection.cpp"
