# gitease_sign_bundle(<target>)
# Signs the macOS app with one fixed certificate after every build, so macOS sees the same app each time.
# Unsigned (ad-hoc) builds look new to the keychain after every rebuild, and "Always Allow" on the
# sign-in question never sticks; signed with one certificate it is asked once (docs/11).
#
# GITEASE_SIGN_IDENTITY names the certificate: "GitEase Developer" (a self-signed code-signing certificate
# made in Keychain Access) when this Mac has one, else empty, and an empty one leaves the build as it is.
# A Developer ID for releases goes here too.

if(APPLE)
    set(_gitease_default_identity "")
    execute_process(COMMAND security find-identity -p codesigning
                    OUTPUT_VARIABLE _gitease_identities ERROR_QUIET OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(_gitease_identities MATCHES "\"GitEase Developer\"")
        set(_gitease_default_identity "GitEase Developer")
    endif()
    set(GITEASE_SIGN_IDENTITY "${_gitease_default_identity}" CACHE STRING
        "Certificate every macOS build is signed with; empty leaves builds unsigned")
endif()

function(gitease_sign_bundle target)
    if(NOT APPLE OR GITEASE_SIGN_IDENTITY STREQUAL "")
        return()
    endif()
    # Last of the target's steps: anything copied into the bundle afterwards would break the seal.
    # The bundled Git LFS is a program of its own and is signed first, then the app around it.
    set(bundle "$<TARGET_BUNDLE_DIR:${target}>")
    set(lfs "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Resources/runtime/git-lfs/git-lfs")
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND sh -c "[ ! -f \"$1\" ] || codesign --force --timestamp=none --sign \"$0\" \"$1\"" "${GITEASE_SIGN_IDENTITY}" "${lfs}"
        COMMAND codesign --force --timestamp=none --sign "${GITEASE_SIGN_IDENTITY}" "${bundle}"
        COMMENT "Signing $<TARGET_FILE_NAME:${target}> with \"${GITEASE_SIGN_IDENTITY}\""
        VERBATIM)
endfunction()
