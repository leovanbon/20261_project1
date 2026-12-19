#include "visualization/view_helpers.hpp"
#include "visualization/views.hpp"

#include <QHeaderView>
#include <QSplitter>
#include <QStringList>
#include <QTableWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace marc::visualization {
namespace {

QString nodeName(const HuffmanNode& node, int id)
{
    return node.symbol < 0 ? QStringLiteral("Node %1").arg(id)
                           : byteName(static_cast<Byte>(node.symbol));
}

} // namespace

HuffmanView::HuffmanView()
{
    auto* layout = new QVBoxLayout(this);
    controls_ = std::make_unique<StepControls>(layout, QStringLiteral("huffman"), [this] { render(); });
    layout->addWidget(new QLabel(QStringLiteral("LZ77 output bytes (hex)")));
    tokenBytes_ = plainLabel();
    tokenBytes_->setObjectName(QStringLiteral("huffmanInput"));
    tokenBytes_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    layout->addWidget(tokenBytes_);
    stage_ = plainLabel();
    stage_->setObjectName(QStringLiteral("huffmanStage"));
    auto font = stage_->font();
    font.setBold(true);
    stage_->setFont(font);
    layout->addWidget(stage_);
    layout->addWidget(new QLabel(QStringLiteral("Priority queue, lowest weight first")));
    queue_ = textOutput(QStringLiteral("Priority queue"), QStringLiteral("huffmanQueue"));
    queue_->setMaximumHeight(67);
    layout->addWidget(queue_);

    auto* splitter = new QSplitter;
    splitter->setChildrenCollapsible(false);
    auto* tablePanel = new QWidget;
    auto* tableLayout = new QVBoxLayout(tablePanel);
    tableLayout->setContentsMargins(0, 0, 0, 0);
    tableLayout->addWidget(new QLabel(QStringLiteral("Frequency and codes")));
    frequencies_ = new QTableWidget(0, 3);
    frequencies_->setAccessibleName(QStringLiteral("Byte frequencies and Huffman codes"));
    frequencies_->setObjectName(QStringLiteral("huffmanFrequencies"));
    frequencies_->setHorizontalHeaderLabels({QStringLiteral("Byte"), QStringLiteral("Count"),
                                             QStringLiteral("Code")});
    frequencies_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    frequencies_->verticalHeader()->hide();
    frequencies_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    frequencies_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    frequencies_->setAlternatingRowColors(true);
    tableLayout->addWidget(frequencies_);
    splitter->addWidget(tablePanel);

    auto* treePanel = new QWidget;
    auto* treeLayout = new QVBoxLayout(treePanel);
    treeLayout->setContentsMargins(0, 0, 0, 0);
    treeLayout->addWidget(new QLabel(QStringLiteral("Tree construction")));
    tree_ = new QTreeWidget;
    tree_->setAccessibleName(QStringLiteral("Huffman tree"));
    tree_->setObjectName(QStringLiteral("huffmanTree"));
    tree_->setHeaderLabels({QStringLiteral("Node"), QStringLiteral("Edge bit"), QStringLiteral("Weight")});
    tree_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    tree_->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    treeLayout->addWidget(tree_);
    splitter->addWidget(treePanel);
    splitter->setStretchFactor(0, 2);
    splitter->setStretchFactor(1, 3);
    layout->addWidget(splitter, 2);

    layout->addWidget(new QLabel(QStringLiteral("Encoded bitstream")));
    bits_ = textOutput(QStringLiteral("Encoded bitstream"), QStringLiteral("huffmanBits"));
    bits_->setMaximumHeight(82);
    layout->addWidget(bits_);
}

void HuffmanView::setReplay(HuffmanReplay replay)
{
    QStringList input;
    for (auto byte : replay.input) {
        input << hexByte(byte);
    }
    tokenBytes_->setText(input.isEmpty() ? QStringLiteral("Empty token stream") : input.join(' '));
    replay_ = std::move(replay);
    controls_->step = 0;
    render();
}

void HuffmanView::render()
{
    const auto& frame = replay_.frames[controls_->step];
    controls_->update(replay_.frames.size());
    const auto& nodes = frame.nodes;
    const auto describe = [&](int id) {
        return QStringLiteral("%1 (%2)").arg(nodeName(nodes[id], id)).arg(nodes[id].weight);
    };
    const bool finished = frame.kind == HuffmanEvent::Kind::finish;
    switch (frame.kind) {
    case HuffmanEvent::Kind::queue:
        stage_->setText(nodes.empty() ? QStringLiteral("Empty input") : QStringLiteral("Queue the byte frequencies"));
        break;
    case HuffmanEvent::Kind::select:
        stage_->setText(QStringLiteral("Select %1 and %2").arg(describe(frame.left), describe(frame.right)));
        break;
    case HuffmanEvent::Kind::merge:
        stage_->setText(QStringLiteral("Merge %1 and %2 into %3")
                        .arg(describe(frame.left), describe(frame.right), describe(frame.parent)));
        break;
    case HuffmanEvent::Kind::finish:
        stage_->setText(QStringLiteral("Encoding complete · %1 bits").arg(replay_.bitCount));
        break;
    }
    QStringList order;
    for (const auto id : frame.queue) {
        order << describe(id);
    }
    queue_->setPlainText(order.isEmpty() ? QStringLiteral("Empty queue") : order.join(QStringLiteral("   →   ")));

    frequencies_->setRowCount(0);
    for (const auto& node : nodes) {
        if (node.symbol < 0) {
            break;
        }
        const int row = frequencies_->rowCount();
        frequencies_->insertRow(row);
        frequencies_->setItem(row, 0, new QTableWidgetItem(byteName(static_cast<Byte>(node.symbol))));
        frequencies_->setItem(row, 1, new QTableWidgetItem(QString::number(node.weight)));
        if (finished) {
            frequencies_->setItem(row, 2, new QTableWidgetItem(bitText(replay_.codes[node.symbol])));
        }
    }

    tree_->clear();
    const auto addNode = [&](auto&& self, int id, const QString& edge) -> QTreeWidgetItem* {
        const auto& node = nodes[id];
        auto* item = new QTreeWidgetItem({nodeName(node, id), edge, QString::number(node.weight)});
        if (id == frame.left || id == frame.right || id == frame.parent) {
            for (int column = 0; column < 3; ++column) {
                auto font = item->font(column);
                font.setBold(true);
                item->setFont(column, font);
                item->setBackground(column, palette().highlight());
                item->setForeground(column, palette().highlightedText());
            }
        }
        if (node.left >= 0) {
            item->addChild(self(self, node.left, QStringLiteral("0")));
            item->addChild(self(self, node.right, QStringLiteral("1")));
        }
        return item;
    };
    if (frame.kind == HuffmanEvent::Kind::select) {
        tree_->addTopLevelItem(addNode(addNode, frame.left, {}));
        tree_->addTopLevelItem(addNode(addNode, frame.right, {}));
    } else if (frame.parent >= 0) {
        tree_->addTopLevelItem(addNode(addNode, frame.parent, {}));
    }
    for (const auto id : frame.queue) {
        if (id != frame.parent) {
            tree_->addTopLevelItem(addNode(addNode, id, {}));
        }
    }
    tree_->expandAll();

    QString bitstream;
    if (finished) {
        for (std::size_t i = 0; i < replay_.bitCount; ++i) {
            if (i != 0 && i % 8 == 0) {
                bitstream += ' ';
            }
            const auto bit = (replay_.bits[i / 8] >> (7 - i % 8)) & 1;
            bitstream += QChar(bit ? '1' : '0');
        }
    }
    bits_->setPlainText(finished ? (bitstream.isEmpty() ? QStringLiteral("Empty bitstream") : bitstream)
                                 : QStringLiteral("Bits appear after the tree is complete."));
}

} // namespace marc::visualization
