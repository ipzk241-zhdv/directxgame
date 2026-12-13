#pragma once

namespace Simulator {
    // A scene's physical convention is fixed for its lifetime. Map zoom and
    // display preferences never change the quantities stored in the simulation.
    enum class UnitSystem { Legacy, SI };

    namespace SI {
        // JPL astrodynamic parameters: https://ssd.jpl.nasa.gov/astro_par.html
        inline constexpr double gravitationalConstant = 6.67430e-11; // m^3 / (kg s^2)
        inline constexpr double metresPerKilometre = 1'000.0;
        inline constexpr double metresPerAU = 149'597'870'700.0;
        inline constexpr double secondsPerDay = 86'400.0;

        constexpr double days(double seconds) { return seconds / secondsPerDay; }
    }

    constexpr double defaultGravityConstant(UnitSystem units) {
        return units == UnitSystem::SI ? SI::gravitationalConstant : 1.0;
    }
}
