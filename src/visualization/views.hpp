#pragma once

#include "visualization/replay.hpp"

#include <QWidget>
#include <memory>

class QLabel;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;
class QTreeWidget;
class QVBoxLayout;

namespace marc::visualization {

class StepControls {
public:
    StepControls(QVBoxLayout* layout, const QString& namePrefix, const std::function<void()>& repaint);
    void update(std::size_t steps);

    std::size_t step = 0;

private:
    QPushButton* previous_;
    QPushButton* next_;
    QPushButton* reset_;
    QLabel* counter_;
};

class LzView : public QWidget {
public:
    LzView();
    void setReplay(ByteView sample, LzReplay replay);

private:
    void render();

    std::unique_ptr<StepControls> controls_;
    QTableWidget* bytes_;
    QLabel* stage_;
    QLabel* range_;
    QLabel* match_;
    QPlainTextEdit* candidates_;
    QPlainTextEdit* tokens_;
    Bytes sample_;
    LzReplay replay_;
};

class HuffmanView : public QWidget {
public:
    HuffmanView();
    void setReplay(HuffmanReplay replay);

private:
    void render();

    std::unique_ptr<StepControls> controls_;
    QLabel* tokenBytes_;
    QLabel* stage_;
    QPlainTextEdit* queue_;
    QTableWidget* frequencies_;
    QTreeWidget* tree_;
    QPlainTextEdit* bits_;
    HuffmanReplay replay_;
};

} // namespace marc::visualization
