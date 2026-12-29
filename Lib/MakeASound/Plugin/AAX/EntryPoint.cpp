// Compiled once, as MakeASoundAAXEntry, and linked into each <Name>-AAX module as
// objects: the plugin's own TU defines describeModule(), and the module's
// ModuleId.cpp the bundle id and the bundle's name.
#include "Adapter.h"
#include "Describe.h"
#include "View.h"
#include "../Realtime/MessageThread.h"

// The SDK's ACF glue, with its shutdown renamed so ours can run first.
#define AAXShutdown AAXShutdown_SDK
#include <AAXLibrary/source/AAX_Init.cpp>
#undef AAXShutdown

AAX_Result GetEffectDescriptions(AAX_ICollection* collection)
{
    if (collection == nullptr)
        return AAX_ERROR_NULL_OBJECT;

    try
    {
        namespace Format = MakeASound::AAX;

        MakeASound::adoptHostMessageThread();
        return Format::describeEffects(*collection,
                                       Format::Adapter::module(),
                                       Format::moduleBundleId(),
                                       Format::modulePackageName());
    }
    catch (...)
    {
        return AAX_ERROR_UNKNOWN_EXCEPTION;
    }
}

// The host unloads the module after this, so nothing of eacp's may outlive it:
// the views' drawing devices first, while this is still the message thread they
// were built on (see VST3/EntryPoint.cpp), then the message thread itself.
AAX_Result AAXShutdown(IACFUnknown* host)
{
    MakeASound::AAX::releaseViewDevices();
    MakeASound::releaseHostMessageThread();
    return AAXShutdown_SDK(host);
}
