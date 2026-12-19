#pragma once

#include "core/archive.hpp"

#include <QMainWindow>
#include <memory>

class QAction;
class QComboBox;
class QLabel;
class QTableWidget;

namespace marc {

QPalette readableSelection(QPalette palette);

class MainWindow : public QMainWindow {
public:
    MainWindow();

private:
    void addFiles();
    void create();
    void open();
    void extract(bool all);
    void inspect();
    void refresh();
    void updateActions();
    void perform(const QString& title, const std::function<void()>& operation);
    std::vector<std::size_t> selection() const;

    QTableWidget* table_;
    QLabel* heading_;
    QLabel* totals_;
    QComboBox* method_;
    QComboBox* level_;
    QAction* addAction_;
    QAction* createAction_;
    QAction* openAction_;
    QAction* extractAction_;
    QAction* extractAllAction_;
    QAction* inspectAction_;
    std::vector<Source> sources_;
    std::unique_ptr<Archive> archive_;
    QString archiveName_;
    bool busy_ = false;
};

} // namespace marc
