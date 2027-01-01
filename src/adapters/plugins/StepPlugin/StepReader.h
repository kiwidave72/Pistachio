#pragma once

#include "ports/IStepReader.h"

#include <mutex>

// Makes triangles of the exact surfaces in a STEP file. They are so fine that a
// print does not show them, except for big assemblies, which would get too many.
class StepReader final : public ports::IStepReader
{
public:
    ports::StepReadResult read(const std::string& path) override;
    std::string version() const override;

private:
    std::mutex m_mutex;   // OpenCASCADE's STEP reader keeps its settings in globals
};
