#include "gui/inspector.hpp"

#include "core/archive.hpp"
#include "visualization/view_helpers.hpp"
#include "visualization/views.hpp"

#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace marc {

Inspector::Inspector(std::optional<InspectorSample> sample, QWidget* parent) : QDialog(parent)
{
    setWindowTitle(QStringLiteral("DEFLATE-style Compression Inspector"));
    resize(870, 720);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 12, 14, 12);
    auto* input = new QHBoxLayout;
    auto* textLabel = new QLabel(QStringLiteral("Sample &text"));
    auto* text = new QLineEdit(QStringLiteral("ABRACADABRA ABRACADABRA"));
    text->setObjectName(QStringLiteral("sampleText"));
    text->setMaxLength(256);
    textLabel->setBuddy(text);
    auto* apply = new QPushButton(QStringLiteral("&Use Text"));
    apply->setObjectName(QStringLiteral("useText"));
    auto* browse = new QPushButton(QStringLiteral("Load &File Sample"));
    browse->setObjectName(QStringLiteral("loadSample"));
    for (auto* button : {apply, browse}) {
        button->setAutoDefault(false);
        button->setCursor(Qt::PointingHandCursor);
    }
    input->addWidget(textLabel);
    input->addWidget(text, 1);
    input->addWidget(apply);
    input->addWidget(browse);
    layout->addLayout(input);
    auto* source = visualization::plainLabel();
    source->setObjectName(QStringLiteral("sampleSource"));
    layout->addWidget(source);

    auto* tabs = new QTabWidget;
    tabs->setObjectName(QStringLiteral("algorithmTabs"));
    auto* lz = new visualization::LzView;
    auto* huffman = new visualization::HuffmanView;
    tabs->addTab(lz, QStringLiteral("&LZ77 tokens"));
    tabs->addTab(huffman, QStringLiteral("&Huffman coding"));
    layout->addWidget(tabs, 1);

    const auto load = [=](ByteView bytes, const QString& name) {
        bytes = bytes.first(std::min(bytes.size(), sampleLimit));
        source->setText(QStringLiteral("%1 · %2 bytes shown · first %3 bytes at most")
                        .arg(name).arg(bytes.size()).arg(sampleLimit));
        auto replay = visualization::replayDeflate(bytes);
        lz->setReplay(bytes, std::move(replay.lz));
        huffman->setReplay(std::move(replay.huffman));
    };
    const auto useText = [=] {
        const auto utf8 = text->text().toUtf8();
        const auto bytes = ByteView(reinterpret_cast<const Byte*>(utf8.constData()),
                                    static_cast<std::size_t>(utf8.size()));
        load(bytes, QStringLiteral("UTF-8 text sample"));
    };
    connect(apply, &QPushButton::clicked, this, useText);
    connect(text, &QLineEdit::returnPressed, this, useText);
    connect(browse, &QPushButton::clicked, this, [this, load] {
        const auto path = QFileDialog::getOpenFileName(this, QStringLiteral("Choose a file sample"));
        if (path.isEmpty()) {
            return;
        }
        try {
            // Sample only the visible prefix, even when the file is too large to archive.
            load(readSample(QFile::encodeName(path).toStdString(), sampleLimit), QFileInfo(path).fileName());
        } catch (const std::exception& error) {
            QMessageBox message(QMessageBox::Warning, windowTitle(), QString::fromUtf8(error.what()),
                                QMessageBox::Ok, this);
            message.setTextFormat(Qt::PlainText);
            message.exec();
        }
    });
    if (sample) {
        load(sample->bytes, sample->label);
    } else {
        useText();
    }
}

} // namespace marc
