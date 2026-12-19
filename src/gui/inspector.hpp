#pragma once

#include "core/compression.hpp"

#include <QDialog>
#include <optional>

namespace marc {

struct InspectorSample {
    Bytes bytes;
    QString label;
};

class Inspector : public QDialog {
public:
    static constexpr std::size_t sampleLimit = 64;

    Inspector(std::optional<InspectorSample> sample, Level level, QWidget* parent);
};

} // namespace marc
