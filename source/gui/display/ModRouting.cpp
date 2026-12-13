#include "ModRouting.h"

#include <algorithm>

namespace relic::gui
{

ModRouting::ModRouting()
    : sourceNodes{ { "LFO 1", Icon::Sine },           { "LFO 2", Icon::Sine },
                   { "ENV: Filter", Icon::Envelope }, { "ENV: Amp", Icon::Envelope },
                   { "Velocity", Icon::Velocity },    { "Mod Wheel", Icon::Wheel } }
    , operatorNodes{ { "Multiply", Icon::Multiply },
                     { "Add", Icon::Plus },
                     { "Curve", Icon::Curve },
                     { "S&H", Icon::SampleHold } }
    , destinationNodes{ { "Filter Cutoff", Icon::Target },
                        { "Osc 1 PWM", Icon::Target },
                        { "Osc 2 Pitch", Icon::Target },
                        { "Filter Res", Icon::Target },
                        { "Amp Level", Icon::Target } }
{
}

void ModRouting::setRoutes(std::vector<Route> newRoutes)
{
    routeList = std::move(newRoutes);
    sendSynchronousChangeMessage();
}

float ModRouting::amountInto(int destination) const noexcept
{
    float sum = 0.0f;
    for (const auto& r : routeList)
        if (r.destination == destination)
            sum += r.amount;
    return sum;
}

bool ModRouting::hasRouteInto(int destination) const noexcept
{
    return std::any_of(routeList.begin(),
                       routeList.end(),
                       [destination](const Route& r) { return r.destination == destination; });
}

} // namespace relic::gui
