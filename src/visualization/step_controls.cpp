#include "visualization/views.hpp"

#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace marc::visualization {

StepControls::StepControls(QVBoxLayout* layout, const QString& prefix, const std::function<void()>& repaint)
{
    auto* row = new QHBoxLayout;
    previous_ = new QPushButton(QStringLiteral("&Previous"));
    next_ = new QPushButton(QStringLiteral("&Next"));
    reset_ = new QPushButton(QStringLiteral("&Reset"));
    previous_->setObjectName(prefix + QStringLiteral("Previous"));
    next_->setObjectName(prefix + QStringLiteral("Next"));
    reset_->setObjectName(prefix + QStringLiteral("Reset"));
    for (auto* button : {previous_, next_, reset_}) {
        button->setAutoDefault(false);
        button->setCursor(Qt::PointingHandCursor);
        row->addWidget(button);
    }
    row->addSpacing(8);
    counter_ = new QLabel;
    counter_->setObjectName(prefix + QStringLiteral("Counter"));
    row->addWidget(counter_, 1);
    layout->addLayout(row);

    QObject::connect(previous_, &QPushButton::clicked, previous_, [this, repaint] {
        --step;
        repaint();
    });
    QObject::connect(next_, &QPushButton::clicked, next_, [this, repaint] {
        ++step;
        repaint();
    });
    QObject::connect(reset_, &QPushButton::clicked, reset_, [this, repaint] {
        step = 0;
        repaint();
    });
}

void StepControls::update(std::size_t steps)
{
    counter_->setText(QStringLiteral("Step %1 of %2").arg(step + 1).arg(steps));
    previous_->setEnabled(step != 0);
    next_->setEnabled(step + 1 < steps);
    reset_->setEnabled(step != 0);
}

} // namespace marc::visualization
