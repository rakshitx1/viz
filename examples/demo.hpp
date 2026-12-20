#pragma once

#include <viz/viz.hpp>

#include <memory>
#include <vector>

struct Demo {
    virtual ~Demo() = default;
    virtual const char* name() const = 0;
    virtual const char* description() const = 0;
    virtual void init(viz::App& app) = 0;
    virtual void step(viz::App& app, bool show_ui) = 0;
};

struct DemoEntry {
    const char* name;
    const char* description;
    std::unique_ptr<Demo> (*create)();
};

std::vector<DemoEntry>& demo_registry();

struct DemoRegistrar {
    DemoRegistrar(const char* name, const char* desc, std::unique_ptr<Demo> (*create)()) {
        demo_registry().push_back({name, desc, create});
    }
};

#define REGISTER_DEMO(ClassName, NameStr, DescStr)                                                                                                                                                     \
    namespace {                                                                                                                                                                                        \
    std::unique_ptr<Demo> create_##ClassName() {                                                                                                                                                       \
        return std::make_unique<ClassName>();                                                                                                                                                          \
    }                                                                                                                                                                                                  \
    const DemoRegistrar reg_##ClassName{NameStr, DescStr, &create_##ClassName};                                                                                                                        \
    }                                                                                                                                                                                                  \
    struct reg_end_##ClassName
