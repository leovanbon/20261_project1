#include "visualization/view_helpers.hpp"
#include "visualization/views.hpp"

#include <QHeaderView>
#include <QScrollBar>
#include <QStringList>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace marc::visualization {
namespace {

constexpr int bytesPerRow = 16;

QString tokenText(const Token& token)
{
    if (token.distance == 0) {
        return QStringLiteral("Literal %1").arg(byteName(token.literal));
    }
    return QStringLiteral("Match (distance %1, length %2)").arg(token.distance).arg(token.length);
}

QString bounds(std::size_t start, std::size_t end)
{
    return start == end ? QStringLiteral("empty") : QStringLiteral("[%1, %2)").arg(start).arg(end);
}

} // namespace

LzView::LzView()
{
    auto* layout = new QVBoxLayout(this);
    controls_ = std::make_unique<StepControls>(layout, QStringLiteral("lz"), [this] { render(); });
    stage_ = plainLabel();
    stage_->setObjectName(QStringLiteral("lzStage"));
    range_ = plainLabel();
    auto stageFont = stage_->font();
    stageFont.setBold(true);
    stage_->setFont(stageFont);
    layout->addWidget(stage_);
    layout->addWidget(range_);

    bytes_ = new QTableWidget(0, bytesPerRow);
    bytes_->setAccessibleName(QStringLiteral("Hexadecimal input bytes and their offsets"));
    bytes_->setObjectName(QStringLiteral("bytePositions"));
    bytes_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    bytes_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    bytes_->setSelectionMode(QAbstractItemView::NoSelection);
    bytes_->setTextElideMode(Qt::ElideNone);
    bytes_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    bytes_->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    bytes_->verticalHeader()->setDefaultSectionSize(28);
    QStringList offsets;
    for (int i = 0; i < bytesPerRow; ++i) {
        offsets << QStringLiteral("+%1").arg(i);
    }
    bytes_->setHorizontalHeaderLabels(offsets);
    layout->addWidget(bytes_);

    match_ = plainLabel();
    layout->addWidget(match_);

    auto* detail = new QHBoxLayout;
    auto* candidateLayout = new QVBoxLayout;
    candidateLayout->addWidget(new QLabel(QStringLiteral("Hash chain candidates")));
    candidates_ = textOutput(QStringLiteral("Hash chain candidates"), QStringLiteral("lzCandidates"));
    candidateLayout->addWidget(candidates_);
    detail->addLayout(candidateLayout, 1);
    auto* tokenLayout = new QVBoxLayout;
    tokenLayout->addWidget(new QLabel(QStringLiteral("Output tokens")));
    tokens_ = textOutput(QStringLiteral("Output tokens"), QStringLiteral("lzTokens"));
    tokenLayout->addWidget(tokens_);
    detail->addLayout(tokenLayout, 1);
    layout->addLayout(detail, 2);
}

void LzView::setReplay(ByteView sample, LzReplay replay)
{
    sample_.assign(sample.begin(), sample.end());
    replay_ = std::move(replay);
    controls_->step = 0;
    bytes_->setRowCount(static_cast<int>((sample_.size() + bytesPerRow - 1) / bytesPerRow));
    bytes_->setFixedHeight(bytes_->horizontalHeader()->sizeHint().height()
                           + bytes_->rowCount() * bytes_->verticalHeader()->defaultSectionSize()
                           + 2 * bytes_->frameWidth());
    QStringList rowOffsets;
    for (int row = 0; row < bytes_->rowCount(); ++row) {
        rowOffsets << QString::number(row * bytesPerRow);
    }
    bytes_->setVerticalHeaderLabels(rowOffsets);
    render();
}

void LzView::render()
{
    const auto step = controls_->step;
    const auto& frame = replay_.frames[step];
    const auto& event = frame.event;
    const auto position = event.position;
    const auto window = position - std::min(position, windowSize);
    const auto lookaheadEnd = std::min(sample_.size(), position + maxMatch);
    controls_->update(replay_.frames.size());

    switch (event.kind) {
    case LzEvent::Kind::search:
        stage_->setText(QStringLiteral("Search at byte %1").arg(position));
        break;
    case LzEvent::Kind::candidate:
        stage_->setText(QStringLiteral("Compare byte %1 with candidate %2").arg(position).arg(*event.candidate));
        break;
    case LzEvent::Kind::token:
        stage_->setText(QStringLiteral("Emit at byte %1 · %2").arg(position).arg(tokenText(event.output)));
        break;
    case LzEvent::Kind::finish:
        stage_->setText(sample_.empty() ? QStringLiteral("Empty input")
                                        : QStringLiteral("Tokens ready for Huffman coding"));
        break;
    }
    range_->setText(QStringLiteral("Input (hex)   ·   Window %1   ·   Lookahead %2   ·   Current match highlighted, candidate underlined")
                    .arg(bounds(window, position), bounds(position, lookaheadEnd)));
    bytes_->clearContents();
    for (std::size_t i = 0; i < sample_.size(); ++i) {
        auto* item = new QTableWidgetItem(hexByte(sample_[i]));
        item->setTextAlignment(Qt::AlignCenter);
        const auto candidate = event.candidate;
        auto font = bytes_->font();
        if (candidate && i >= *candidate && i < *candidate + std::max<std::size_t>(1, event.matched)) {
            font.setUnderline(true);
        }
        const auto length = event.kind == LzEvent::Kind::token ? event.output.length : event.matched;
        if (i == position || (i > position && i < position + length)) {
            font.setBold(true);
            item->setBackground(palette().highlight());
            item->setForeground(palette().highlightedText());
        } else if (i >= window && i < position) {
            item->setBackground(palette().alternateBase());
        }
        item->setFont(font);
        item->setToolTip(QStringLiteral("Offset %1 · %2").arg(i).arg(byteName(sample_[i])));
        bytes_->setItem(static_cast<int>(i / bytesPerRow), static_cast<int>(i % bytesPerRow), item);
    }

    QStringList sequence;
    const auto matchLength = event.kind == LzEvent::Kind::token ? event.output.length : event.matched;
    for (std::size_t i = 0; i < matchLength; ++i) {
        sequence << hexByte(sample_[position + i]);
    }
    match_->setText(QStringLiteral("Best distance %1, length %2   ·   Matched bytes %3   ·   %4 candidates / %5 comparisons so far")
                    .arg(event.best.distance).arg(event.best.length).arg(sequence.isEmpty() ? QStringLiteral("none")
                                                                                         : sequence.join(' '))
                    .arg(event.stats.candidates).arg(event.stats.comparisons));

    QStringList visited;
    for (std::size_t i = frame.searchStart; i <= step; ++i) {
        const auto& candidate = replay_.frames[i].event;
        if (candidate.candidate) {
            visited << QString::number(*candidate.candidate);
        }
    }
    QStringList chain;
    for (const auto offset : replay_.frames[frame.searchStart].chain) {
        chain << QString::number(offset);
    }
    candidates_->setPlainText(QStringLiteral("Bucket %1\nIn-window chain: %2\nExamined this search: %3")
                              .arg(event.bucket ? QString::number(*event.bucket) : QStringLiteral("n/a"),
                                   chain.isEmpty() ? QStringLiteral("empty") : chain.join(QStringLiteral(" → ")),
                                   visited.isEmpty() ? QStringLiteral("none") : visited.join(QStringLiteral(", "))));
    QStringList output;
    for (std::size_t i = 0; i < frame.tokenCount; ++i) {
        output << QStringLiteral("%1  %2").arg(i + 1, 2).arg(tokenText(replay_.tokens[i]));
    }
    tokens_->setPlainText(output.isEmpty() ? QStringLiteral("No tokens emitted") : output.join('\n'));
    tokens_->verticalScrollBar()->setValue(tokens_->verticalScrollBar()->maximum());
}

} // namespace marc::visualization
