#include <cstdio>
#include <memory>
#include <stdexcept>
#include <vector>

namespace zoo {

struct Animal {
    virtual ~Animal() = default;
    virtual const char* Sound() const = 0;
    virtual int Legs() const {
        return 4;
    }
};

struct Pet {
    virtual ~Pet() = default;
    virtual const char* Owner() const {
        return "nobody";
    }
};

struct Dog : Animal {
    const char* Sound() const override {
        return "woof";
    }
};

struct Puppy final : Dog, Pet {
    const char* Sound() const override {
        return "yip";
    }
    const char* Owner() const override {
        return "kid";
    }
};

struct Bird : Animal {
    const char* Sound() const override {
        return "tweet";
    }
    int Legs() const override {
        return 2;
    }
};

struct Flyer : virtual Animal {
    virtual int Altitude() const {
        return 100;
    }
};

struct Swimmer : virtual Animal {
    virtual int Depth() const {
        return 10;
    }
};

struct Duck final : Flyer, Swimmer {
    const char* Sound() const override {
        return "quack";
    }
};

template <typename T>
struct Box : Animal {
    T value{};
    const char* Sound() const override {
        return "box";
    }
};

}

namespace {

struct Hidden : zoo::Bird {
    int Legs() const override {
        return 3;
    }
};

struct Failure : std::runtime_error {
    Failure() : std::runtime_error("failure") {}
};

}

int main(int argc, char**) {
    std::vector<std::unique_ptr<zoo::Animal>> animals;
    animals.push_back(std::make_unique<zoo::Dog>());
    animals.push_back(std::make_unique<zoo::Puppy>());
    animals.push_back(std::make_unique<zoo::Bird>());
    animals.push_back(std::make_unique<zoo::Duck>());
    animals.push_back(std::make_unique<zoo::Box<int>>());
    animals.push_back(std::make_unique<zoo::Box<double>>());
    animals.push_back(std::make_unique<Hidden>());

    for (const auto& animal : animals) {
        const zoo::Animal& reference = *animal;
        std::printf("%s %d %s\n", reference.Sound(), reference.Legs(), typeid(reference).name());

        if (auto* pet = dynamic_cast<zoo::Pet*>(animal.get())) {
            std::printf("owner %s\n", pet->Owner());
        }
    }

    try {
        if (argc > 5) {
            throw Failure();
        }
    } catch (const std::exception& error) {
        std::printf("%s\n", error.what());
    }

    return 0;
}
