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
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStyleOptionToolButton>
#include <QToolButton>
#include <QVBoxLayout>

namespace
{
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
    , m_note(new QLabel)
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
    apply();
    connect(m_button, &QToolButton::toggled, this, [this](bool open) {
        stateGroup(QStringLiteral("Panel")).writeEntry(m_name + QStringLiteral("Open"), open);
        apply();
        Q_EMIT toggled(open);
    });
}

PanelSection::~PanelSection() = default;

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
    m_noteText = note;
    m_note->setToolTip(note);
    m_note->setText(m_note->fontMetrics().elidedText(note, Qt::ElideMiddle, m_note->width()));
}

QSplitter *PanelSection::splitter() const
{
    auto *splitter = qobject_cast<QSplitter *>(parentWidget());
    return splitter && splitter->orientation() == Qt::Vertical ? splitter : nullptr;
}

void PanelSection::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    setNote(m_noteText);
}

void PanelSection::rememberHeight()
{
    if (isOpen() && splitter() && height() != m_openHeight) {
        m_openHeight = height();
        stateGroup(QStringLiteral("Panel")).writeEntry(m_name + QStringLiteral("Height"), m_openHeight);
    }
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
    if (!isOpen() || !parent || m_openHeight <= 0) {
        return;
    }
    // At the expense of the first part, the files.
    const int wanted = m_openHeight;
    QList<int> sizes = parent->sizes();
    const int index = parent->indexOf(this);
    if (index > 0) {
        sizes[0] = qMax(0, sizes.at(0) - (wanted - sizes.at(index)));
        sizes[index] = wanted;
        parent->setSizes(sizes);
    }
}

#include "moc_panelsection.cpp"
