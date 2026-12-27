/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "commitlist.h"

#include <KColorScheme>
#include <KFormat>
#include <KLocalizedString>

#include <QApplication>
#include <QHeaderView>
#include <QLocale>
#include <QPainter>
#include <QScrollBar>
#include <QStyledItemDelegate>

Q_DECLARE_METATYPE(GitRepository::Ref)

namespace
{
constexpr int RefsRole = CommitList::RefsRole;

/// The labels in front of the subject, colored as in the log of TortoiseGit.
class SubjectDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const auto refs = index.data(RefsRole).value<QList<GitRepository::Ref>>();
        if (refs.isEmpty()) {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }
        QStyleOptionViewItem item = option;
        initStyleOption(&item, index);
        const QString subject = item.text;
        const QStyle *style = item.widget ? item.widget->style() : QApplication::style();
        QRect area = style->subElementRect(QStyle::SE_ItemViewItemText, &item, item.widget).adjusted(2, 0, -2, 0);
        item.text.clear();
        style->drawControl(QStyle::CE_ItemViewItem, &item, painter, item.widget);

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        QFont font = option.font;
        font.setPointSizeF(font.pointSizeF() * 0.85);
        const QFontMetrics metrics(font);
        const KColorScheme scheme(QPalette::Active, KColorScheme::View);
        for (const GitRepository::Ref &ref : refs) {
            // The labels leave at least half of the width to the subject; a short name like "v1" fits as it is.
            const int natural = metrics.horizontalAdvance(ref.name) + 10;
            const int width = qMin(natural, area.width() / 2);
            if (width < qMin(natural, 24)) {
                break;
            }
            QRectF label(area.left() + 0.5, area.center().y() - metrics.height() / 2 - 0.5, width, metrics.height() + 1);
            const auto [background, foreground] = colors(ref.kind);
            painter->setPen(scheme.foreground(foreground).color());
            painter->setBrush(scheme.background(background));
            painter->drawRoundedRect(label, 3, 3);
            font.setBold(ref.kind == GitRepository::Ref::Current);
            painter->setFont(font);
            painter->setPen(scheme.foreground(KColorScheme::NormalText).color());
            painter->drawText(label, Qt::AlignCenter, metrics.elidedText(ref.name, Qt::ElideMiddle, width - 6));
            area.setLeft(area.left() + width + 5);
        }
        painter->setFont(item.font);
        painter->setPen(item.palette.color(item.state & QStyle::State_Selected ? QPalette::HighlightedText : QPalette::Text));
        painter->drawText(area, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, item.fontMetrics.elidedText(subject, Qt::ElideRight, area.width()));
        painter->restore();
    }

private:
    static std::pair<KColorScheme::BackgroundRole, KColorScheme::ForegroundRole> colors(GitRepository::Ref::Kind kind)
    {
        switch (kind) {
        case GitRepository::Ref::Current:
            return {KColorScheme::NegativeBackground, KColorScheme::NegativeText};
        case GitRepository::Ref::Local:
            return {KColorScheme::PositiveBackground, KColorScheme::PositiveText};
        case GitRepository::Ref::Remote:
            return {KColorScheme::NeutralBackground, KColorScheme::NeutralText};
        case GitRepository::Ref::Tag:
            break;
        }
        return {KColorScheme::ActiveBackground, KColorScheme::ActiveText};
    }
};
}

CommitList::CommitList(QWidget *parent)
    : QTreeWidget(parent)
{
    setColumnCount(2);
    setHeaderHidden(true);
    setRootIsDecorated(false);
    setUniformRowHeights(true);
    setAllColumnsShowFocus(true);
    setTextElideMode(Qt::ElideRight);
    header()->setStretchLastSection(false);
    header()->setSectionResizeMode(0, QHeaderView::Stretch);
    header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    setItemDelegateForColumn(0, new SubjectDelegate(this));
}

QAbstractItemDelegate *CommitList::subjectDelegate(QObject *parent)
{
    return new SubjectDelegate(parent);
}

void CommitList::setRefs(QTreeWidgetItem *item, int column, const QList<GitRepository::Ref> &refs)
{
    item->setData(column, RefsRole, QVariant::fromValue(refs));
}

QString CommitList::age(const QDateTime &date, const QDateTime &now)
{
    const qint64 minutes = qMax<qint64>(0, date.secsTo(now) / 60);
    if (minutes < 60) {
        return i18nc("@item:intable how long ago, keep it short", "%1 min", minutes);
    }
    if (minutes < 24 * 60) {
        return i18nc("@item:intable how long ago, in hours, keep it short", "%1 h", minutes / 60);
    }
    const qint64 days = date.toLocalTime().date().daysTo(now.toLocalTime().date());
    if (days <= 30) {
        return i18ncp("@item:intable how long ago, keep it short", "%1 day", "%1 days", int(days));
    }
    return QLocale().toString(date.toLocalTime().date(), QLocale::ShortFormat);
}

void CommitList::setCommits(const QList<GitRepository::Commit> &commits)
{
    const int scrollPosition = verticalScrollBar()->value();
    clear();
    const QDateTime now = QDateTime::currentDateTime();
    const KFormat format;
    for (const GitRepository::Commit &commit : commits) {
        auto *item = new QTreeWidgetItem(this, {commit.subject, age(commit.date, now)});
        item->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
        item->setForeground(1, palette().brush(QPalette::PlaceholderText));
        item->setData(0, RefsRole, QVariant::fromValue(commit.refs));
        QStringList names;
        for (const GitRepository::Ref &ref : commit.refs) {
            names.append(ref.name.toHtmlEscaped());
            if (ref.kind == GitRepository::Ref::Current) {
                QFont font = item->font(0);
                font.setBold(true);
                item->setFont(0, font);
            }
        }
        const QString labels = names.isEmpty() ? QString() : QStringLiteral("<br/><b>%1</b>").arg(names.join(QLatin1String(", ")));
        const QString toolTip = QStringLiteral("%1<br/>%2 · %3 · %4%5")
                                    .arg(commit.subject.toHtmlEscaped(),
                                         commit.shortHash,
                                         commit.author.toHtmlEscaped(),
                                         format.formatRelativeDateTime(commit.date, QLocale::ShortFormat),
                                         labels);
        item->setToolTip(0, toolTip);
        item->setToolTip(1, toolTip);
    }
    verticalScrollBar()->setValue(scrollPosition);
}

#include "moc_commitlist.cpp"
