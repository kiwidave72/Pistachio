#pragma once

#include "ports/IComponentFeatureReader.h"
#include "ports/IStepReader.h"

#include <mutex>

// Makes triangles of the exact surfaces in a STEP file. They are so fine that a
// print does not show them, except for big assemblies, which would get too many.
class StepReader final : public ports::IStepReader, public ports::IComponentFeatureReader
{
public:
    ports::StepReadResult read(const std::string& path) override;
    std::string version() const override;
    std::string saveParts(const std::string& path, const domain::v1::Mesh& mesh,
        const std::vector<ports::StepPart>& wanted, const std::function<void(std::size_t)>& saved) override;

    std::string readFeatures(const std::string& path, domain::v1::ComponentFile& file) override;
    std::string featureVersion() const override;

private:
    std::mutex m_mutex;   // OpenCASCADE's STEP reader keeps its settings in globals
};
