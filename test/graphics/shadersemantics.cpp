#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

namespace {

std::string readShader(std::string_view name) {
    auto path = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() / "glsl" / name;
    std::ifstream stream(path);
    return std::string(
        std::istreambuf_iterator<char>(stream),
        std::istreambuf_iterator<char>());
}

} // namespace

TEST(OITModelShader, transparent_material_keeps_authored_alpha_and_lighting) {
    auto shader = readShader("f_oit_model.glsl");
    ASSERT_FALSE(shader.empty());

    auto textureAlpha = shader.find("float diffuseAlpha = mainTexSample.a;");
    auto applyTextureAlpha = shader.find("objectAlpha *= diffuseAlpha;");
    auto lightLoop = shader.find("for (int i = 0; i < uNumLights; ++i)");
    auto litColor = shader.find("vec3 objectColor = lighting * uColor.rgb * diffuseColor;");
    auto addedColor = shader.find("vec3 added = objectColor * objectAlpha * (1.0 - fog);");
    auto writeAdded = shader.find("fragAdditive = vec4(added, 0.0);");

    EXPECT_NE(std::string::npos, textureAlpha);
    EXPECT_NE(std::string::npos, applyTextureAlpha);
    EXPECT_NE(std::string::npos, lightLoop);
    EXPECT_NE(std::string::npos, litColor);
    EXPECT_NE(std::string::npos, addedColor);
    EXPECT_NE(std::string::npos, writeAdded);
    EXPECT_LT(textureAlpha, applyTextureAlpha);
    EXPECT_LT(lightLoop, litColor);
    EXPECT_LT(litColor, addedColor);
    EXPECT_LT(addedColor, writeAdded);

    // The old path replaced texture alpha with RGB luminance before lighting,
    // which made a blue additive texture visible even under zero light.
    EXPECT_EQ(std::string::npos, shader.find("diffuseAlpha = rgbToLuma(mainTexSample.rgb);"));
    // An additive surface's light no longer counts as coverage in the
    // weighted layer, which hid what was behind it.
    EXPECT_EQ(std::string::npos, shader.find("objectAlpha = clamp(rgbToLuma(objectColor), 0.0, 1.0);"));
    // A surface that blends to nothing is not discarded. With a discard where
    // the alpha is worked out, Apple's driver loses solid surfaces; with one in
    // the additive branch, it draws the Force Sight glow wrong.
    auto glow = shader.find("if (uForceSight != 0 && isFeatureEnabled(FEATURE_FORCEGLOW)) {");
    ASSERT_NE(std::string::npos, glow);
    EXPECT_GT(applyTextureAlpha, shader.rfind("discard;", glow));
    EXPECT_EQ(std::string::npos, shader.find("discard;", addedColor));
}

TEST(OITParticleShader, lightening_particle_adds_its_colour_weighted_by_its_texture_alpha) {
    auto shader = readShader("f_oit_particles.glsl");
    ASSERT_FALSE(shader.empty());

    auto alpha = shader.find("float objectAlpha = uParticles[fragInstanceID].color.a * mainTexSample.a;");
    auto additive = shader.find("if (isFeatureEnabled(FEATURE_ADDITIVE)) {");
    auto writeAdded = shader.find("fragAdditive = vec4(objectColor * objectAlpha, 0.0);");

    EXPECT_NE(std::string::npos, alpha);
    EXPECT_NE(std::string::npos, additive);
    EXPECT_NE(std::string::npos, writeAdded);
    EXPECT_LT(alpha, additive);
    EXPECT_LT(additive, writeAdded);

    // The old path replaced the texture's alpha with its colour's luminance,
    // which filled out each particle's square round the galaxy map's sun.
    EXPECT_EQ(std::string::npos, shader.find("rgbToLuma"));
}
