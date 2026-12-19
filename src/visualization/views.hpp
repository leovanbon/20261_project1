#pragma once

#include "visualization/replay.hpp"

#include <QWidget>
#include <memory>

class QComboBox;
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
    explicit LzView(Level level);
    void setSample(ByteView sample);

private:
    void render();

    Level level_;
    std::unique_ptr<StepControls> controls_;
    QComboBox* finder_;
    QTableWidget* bytes_;
    QLabel* stage_;
    QLabel* range_;
    QLabel* match_;
    QPlainTextEdit* candidates_;
    QPlainTextEdit* tokens_;
    QTableWidget* comparison_;
    Bytes sample_;
    LzReplay hash_;
    LzReplay brute_;
};

class HuffmanView : public QWidget {
public:
    HuffmanView();
    void setSample(ByteView sample);

private:
    void render();

    std::unique_ptr<StepControls> controls_;
    QLabel* stage_;
    QPlainTextEdit* queue_;
    QTableWidget* frequencies_;
    QTreeWidget* tree_;
    QPlainTextEdit* bits_;
    HuffmanReplay replay_;
};

} // namespace marc::visualization
