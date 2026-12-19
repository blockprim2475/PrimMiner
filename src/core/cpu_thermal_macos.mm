#import <Foundation/Foundation.h>
#include <string>
namespace primminer {
std::string macos_thermal_state(){
    @autoreleasepool {
        switch ([[NSProcessInfo processInfo] thermalState]) {
            case NSProcessInfoThermalStateNominal: return "Nominal";
            case NSProcessInfoThermalStateFair: return "Fair";
            case NSProcessInfoThermalStateSerious: return "Serious";
            case NSProcessInfoThermalStateCritical: return "Critical";
            default: return {};
        }
    }
}
}
