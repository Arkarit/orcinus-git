/*
 * SPDX-FileCopyrightText: 2026 Orcinus contributors
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef ORCINUSGIT_PANELSECTION_H
#define ORCINUSGIT_PANELSECTION_H

#include <QWidget>

class QLabel;
class QSplitter;
class QToolButton;

/// A part of the panel that can be collapsed to its header, e.g. "Last Commits". In a splitter it
/// keeps the height it had.
class PanelSection : public QWidget
{
    Q_OBJECT

public:
    /// @param name The state is kept under this name; also the object name of the button.
    /// @param height The height until the user changes it.
    PanelSection(const QString &name, const QString &title, QWidget *content, int height, bool openByDefault, QWidget *parent = nullptr);
    ~PanelSection() override;

    bool isOpen() const;
    void setOpen(bool open);
    /// The user has dragged a border of the splitter.
    void rememberHeight();
    /// Takes the height it had, also after it was put into another splitter.
    void restoreHeight();
    /// A short text at the right of the header, also while it is collapsed.
    void setNote(const QString &note);

Q_SIGNALS:
    /// By the user or by setOpen().
    void toggled(bool open);

protected:
    void resizeEvent(QResizeEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void apply();
    QSplitter *splitter() const;

    const QString m_name;
    QToolButton *m_button;
    QLabel *m_note;
    QString m_noteText;
    QWidget *m_content;
    int m_openHeight = 0;
};

#endif
