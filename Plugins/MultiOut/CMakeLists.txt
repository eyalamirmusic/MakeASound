# Two aux outputs beside the main one, for each format's multi-out path.
makeasound_add_plugin(MultiOut
        FORMATS VST3 AAX CLAP
        OUTPUT_NAME "MakeASound MultiOut"
        BUNDLE_ID com.makeasound.multiout
        SOURCES MultiOutPlugin.cpp)
