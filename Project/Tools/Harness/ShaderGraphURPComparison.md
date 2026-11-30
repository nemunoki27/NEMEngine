# Shader GraphのUnity 6 URP照合表

Unity 6.0のShader Graph 17を基準に、変更前のNEMEngineの登録ノード166種類を照合対象とする。表には対応するノードと、確認済みの差分またはNEMEngine固有の用途を記載する。空欄は対応先の確認まで。数式・既定値・ステージ・境界値の一致は別途検証する。

照合には、公式マニュアルとUnityの「6000.0/staging」ブランチにあるShader Graphのノード実装を使用した。実装の参照先は [Unity Graphics](https://github.com/Unity-Technologies/Graphics/tree/6000.0/staging/Packages/com.unity.shadergraph/Editor/Data/Nodes)。

手元の `HeatDistortion` では Scene Position のワールド座標が Scene Color のUVに接続されている。画面をゆがめる場合は Screen Position の Default を基準UVにする。透明Unlitで画面UVにノイズを加えて Scene Color を読む構成は、コンパイルテストに含める。

## 照合の範囲

- 透視と平行投影の画面座標、数値の型変換、ノイズ、ノードの設定値はNEMEngineのコンパイル・GPU読戻しで確認した。Unity実機との全ノードの画像比較は未実施。
- Litの反射計算はNEMEngineのPBRを使用する。URPのPreserve Specular Lightingは未対応。
- Light2Dは1描画レイヤーにつき64灯、Freeformの輪郭は16頂点まで。2Dの影とボリュームライトは未対応。
- C#からのMeshRenderer全体へのPropertyBlock設定は現在の全サブメッシュへ適用する。Renderer全体の値とサブメッシュの値を別に保持するUnityの優先順位は未対応。

| NEMEngine | Unity公式資料 | 差分・備考 |
|---|---|---|
| Redirect Node | [Redirect](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Redirect-Node.html) | 編集時だけ経路を整形 |
| Decal Surface | [URP Decal](https://docs.unity3d.com/6000.0/Documentation/Manual/urp/prebuilt-shader-graphs-urp-decal.html) |  |
| PBR Surface | [URP Lit](https://docs.unity3d.com/6000.0/Documentation/Manual/urp/prebuilt-shader-graphs-urp-lit.html) |  |
| Unlit Surface | [URP Unlit and Canvas](https://docs.unity3d.com/6000.0/Documentation/Manual/urp/prebuilt-shader-graphs-urp-unlit.html) |  |
| Post Process | [URP Fullscreen](https://docs.unity3d.com/6000.0/Documentation/Manual/urp/prebuilt-shader-graphs-urp-fullscreen.html) |  |
| Ray Tracing Effect | — | 専用Graph出力を削除 |
| Vertex | [URP Vertex Context](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Master-Stack.html) |  |
| Parameter | [公式資料](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Properties-Reference.html) | BlackboardのProperty参照に相当 |
| Constant | [Constant](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Constant-Node.html) |  |
| Keyword | [Keyword](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Keyword-Node.html) |  |
| UV | [UV](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/UV-Node.html) |  |
| World Normal | [Normal Vector](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Normal-Vector-Node.html) |  |
| World Position | [Position](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Position-Node.html) |  |
| Object Position | [Position](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Position-Node.html) |  |
| Object Normal | [Normal Vector](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Normal-Vector-Node.html) |  |
| Object Tangent | [Tangent Vector](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Tangent-Vector-Node.html) |  |
| View Direction | [View Direction](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/View-Direction-Node.html) |  |
| Screen Position | [Screen Position](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Screen-Position-Node.html) | 出力モードと座標原点を変更。Viewportのオフセットを考慮 |
| Particle Data | [公式資料](https://docs.unity3d.com/6000.0/Documentation/Manual/PartSysVertexStreams.html) | UnityではRendererの頂点ストリームから供給 |
| Vertex Color | [Vertex Color](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Vertex-Color-Node.html) |  |
| Time | [Time](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Time-Node.html) |  |
| Add | [Add](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Add-Node.html) |  |
| Subtract | [Subtract](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Subtract-Node.html) |  |
| Multiply | [Multiply](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Multiply-Node.html) |  |
| Divide | [Divide](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Divide-Node.html) |  |
| Power | [Power](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Power-Node.html) |  |
| Minimum | [Minimum](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Minimum-Node.html) |  |
| Maximum | [Maximum](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Maximum-Node.html) |  |
| Dot Product | [Dot Product](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Dot-Product-Node.html) |  |
| Cross Product | [Cross Product](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Cross-Product-Node.html) | Float3入力を個別に変換 |
| Distance | [Distance](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Distance-Node.html) |  |
| Reflect | [Reflection](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Reflection-Node.html) |  |
| Lerp | [Lerp](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Lerp-Node.html) | 入力3つを最小の非スカラー幅に揃える |
| Clamp | [Clamp](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Clamp-Node.html) |  |
| Smoothstep | [Smoothstep](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Smoothstep-Node.html) |  |
| Step | [Step](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Step-Node.html) |  |
| Branch | [Branch](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Branch-Node.html) |  |
| One Minus | [One Minus](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/One-Minus-Node.html) |  |
| Saturate | [Saturate](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Saturate-Node.html) |  |
| Sine | [Sine](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Sine-Node.html) |  |
| Cosine | [Cosine](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Cosine-Node.html) |  |
| Absolute | [Absolute](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Absolute-Node.html) |  |
| Floor | [Floor](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Floor-Node.html) |  |
| Fraction | [Fraction](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Fraction-Node.html) |  |
| Square Root | [Square Root](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Square-Root-Node.html) |  |
| Negate | [Negate](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Negate-Node.html) |  |
| Normalize | [Normalize](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Normalize-Node.html) |  |
| Length | [Length](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Length-Node.html) |  |
| Remap | [Remap](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Remap-Node.html) |  |
| Tiling And Offset | [Tiling And Offset](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Tiling-And-Offset-Node.html) |  |
| Polar Coordinates | [Polar Coordinates](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Polar-Coordinates-Node.html) | 角度の定数を参照実装と同じ値に変更 |
| Rotate | [Rotate](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Rotate-Node.html) |  |
| Split | [Split](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Split-Node.html) | 存在しない成分をゼロにする |
| Combine | [Combine](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Combine-Node.html) |  |
| Sample Texture 2D | [Sample Texture 2D](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Sample-Texture-2D-Node.html) |  |
| Sampler State | [Sampler State](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Sampler-State-Node.html) |  |
| Unpack Normal | [Normal Unpack](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Normal-Unpack-Node.html) |  |
| Scene Color | [Scene Color](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Scene-Color-Node.html) | 未接続時の画面UV、Viewport変換、RGBのOutに変更 |
| Scene Depth | [Scene Depth](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Scene-Depth-Node.html) | Linear01・Raw・Eyeを追加 |
| Scene Normal | — | NEMEngineのGBuffer法線 |
| Scene Position | — | NEMEngineのGBuffer位置 |
| Scene Material | — | NEMEngineのGBufferマテリアル値 |
| Scene Emissive | — | NEMEngineのGBuffer発光 |
| Scene Flags | — | NEMEngineのGBufferフラグ |
| Trace Scene | — | 専用Graphノードを削除 |
| Fresnel Effect | [Fresnel Effect](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Fresnel-Effect-Node.html) |  |
| Simple Noise | [Simple Noise](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Simple-Noise-Node.html) | 3オクターブとハッシュの既定・選択を揃える |
| Dither | [Dither](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Dither-Node.html) | 入力のスクリーンUVをピクセル座標へ変換 |
| Voronoi | [Voronoi](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Voronoi-Node.html) | セル中心の計算とCellsの値を揃える |
| Sub Graph | [Sub graph](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Sub-graph-Node.html) |  |
| Custom Function | [Custom Function](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Custom-Function-Node.html) |  |
| Exponential | [Exponential](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Exponential-Node.html) |  |
| Log | [Log](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Log-Node.html) |  |
| Reciprocal | [Reciprocal](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Reciprocal-Node.html) |  |
| Reciprocal Square Root | [Reciprocal Square Root](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Reciprocal-Square-Root-Node.html) |  |
| Ceiling | [Ceiling](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Ceiling-Node.html) |  |
| Round | [Round](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Round-Node.html) |  |
| Sign | [Sign](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Sign-Node.html) |  |
| Truncate | [Truncate](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Truncate-Node.html) |  |
| Arccosine | [Arccosine](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Arccosine-Node.html) |  |
| Arcsine | [Arcsine](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Arcsine-Node.html) |  |
| Arctangent | [Arctangent](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Arctangent-Node.html) |  |
| Degrees To Radians | [Degrees To Radians](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Degrees-To-Radians-Node.html) |  |
| Hyperbolic Cosine | [Hyperbolic Cosine](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Hyperbolic-Cosine-Node.html) |  |
| Hyperbolic Sine | [Hyperbolic Sine](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Hyperbolic-Sine-Node.html) |  |
| Hyperbolic Tangent | [Hyperbolic Tangent](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Hyperbolic-Tangent-Node.html) |  |
| Radians To Degrees | [Radians To Degrees](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Radians-To-Degrees-Node.html) |  |
| Tangent | [Tangent](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Tangent-Node.html) |  |
| Sawtooth Wave | [Sawtooth Wave](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Sawtooth-Wave-Node.html) |  |
| Square Wave | [Square Wave](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Square-Wave-Node.html) |  |
| Triangle Wave | [Triangle Wave](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Triangle-Wave-Node.html) |  |
| Preview | [Preview](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Preview-Node.html) |  |
| Modulo | [Modulo](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Modulo-Node.html) |  |
| Arctangent2 | [Arctangent2](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Arctangent2-Node.html) |  |
| Posterize | [Posterize](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Posterize-Node.html) |  |
| DDX | [DDX](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/DDX-Node.html) |  |
| DDXY | [DDXY](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/DDXY-Node.html) |  |
| DDY | [DDY](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/DDY-Node.html) |  |
| Inverse Lerp | [Inverse Lerp](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Inverse-Lerp-Node.html) |  |
| Noise Sine Wave | [Noise Sine Wave](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Noise-Sine-Wave-Node.html) |  |
| Random Range | [Random Range](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Random-Range-Node.html) |  |
| Projection | [Projection](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Projection-Node.html) |  |
| Rejection | [Rejection](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Rejection-Node.html) |  |
| Rotate About Axis | [Rotate About Axis](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Rotate-About-Axis-Node.html) |  |
| Sphere Mask | [Sphere Mask](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Sphere-Mask-Node.html) |  |
| Transform | [Transform](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Transform-Node.html) | 座標系・行列規約の比較が必要 |
| Matrix 2x2 | [Matrix 2x2](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Matrix-2x2-Node.html) |  |
| Matrix 3x3 | [Matrix 3x3](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Matrix-3x3-Node.html) |  |
| Matrix 4x4 | [Matrix 4x4](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Matrix-4x4-Node.html) |  |
| Matrix Construction | [Matrix Construction](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Matrix-Construction-Node.html) |  |
| Matrix Determinant | [Matrix Determinant](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Matrix-Determinant-Node.html) |  |
| Matrix Transpose | [Matrix Transpose](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Matrix-Transpose-Node.html) |  |
| Matrix Split | [Matrix Split](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Matrix-Split-Node.html) |  |
| Transformation Matrix | [Transformation Matrix](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Transformation-Matrix-Node.html) |  |
| Channel Mixer | [Channel Mixer](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Channel-Mixer-Node.html) | 係数をノード設定に変更 |
| Contrast | [Contrast](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Contrast-Node.html) |  |
| Hue | [Hue](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Hue-Node.html) |  |
| Invert Colors | [Invert Colors](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Invert-Colors-Node.html) |  |
| Channel Mask | [Channel Mask](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Channel-Mask-Node.html) |  |
| Flip | [Flip](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Flip-Node.html) |  |
| Swizzle | [Swizzle](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Swizzle-Node.html) |  |
| Replace Color | [Replace Color](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Replace-Color-Node.html) |  |
| Saturation | [Saturation](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Saturation-Node.html) |  |
| White Balance | [White Balance](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/White-Balance-Node.html) |  |
| Blend | [Blend](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Blend-Node.html) |  |
| Color Mask | [Color Mask](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Color-Mask-Node.html) |  |
| Normal Blend | [Normal Blend](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Normal-Blend-Node.html) |  |
| Normal From Height | [Normal From Height](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Normal-From-Height-Node.html) |  |
| Normal Strength | [Normal Strength](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Normal-Strength-Node.html) |  |
| Colorspace Conversion | [Colorspace Conversion](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Colorspace-Conversion-Node.html) |  |
| Bitangent Vector | [Bitangent Vector](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Bitangent-Vector-Node.html) |  |
| Blackbody | [Blackbody](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Blackbody-Node.html) |  |
| Gradient | [Gradient](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Gradient-Node.html) |  |
| Sample Gradient | [Sample Gradient](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Sample-Gradient-Node.html) |  |
| Dielectric Specular | [Dielectric Specular](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Dielectric-Specular-Node.html) | RangeとIORをノード設定に変更。Customの既定IORは1 |
| Metal Reflectance | [Metal Reflectance](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Metal-Reflectance-Node.html) |  |
| Camera | [Camera](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Camera-Node.html) |  |
| Object | [Object](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Object-Node.html) |  |
| Screen | [Screen](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Screen-Node.html) |  |
| Vertex ID | [Vertex ID](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Vertex-ID-Node.html) |  |
| Is Front Face | [Is Front Face](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Is-Front-Face-Node.html) |  |
| Texture Size | [Texture Size](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Texture-Size-Node.html) |  |
| Sample Texture 2D LOD | [Sample Texture 2D LOD](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Sample-Texture-2D-LOD-Node.html) |  |
| Checkerboard | [Checkerboard](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Checkerboard-Node.html) |  |
| Gradient Noise | [Gradient Noise](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Gradient-Noise-Node.html) | 勾配を決めるハッシュと選択を揃える |
| Ellipse | [Ellipse](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Ellipse-Node.html) |  |
| Rectangle | [Rectangle](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Rectangle-Node.html) |  |
| Polygon | [Polygon](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Polygon-Node.html) |  |
| Rounded Rectangle | [Rounded Rectangle](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Rounded-Rectangle-Node.html) |  |
| Rounded Polygon | [Rounded Polygon](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Rounded-Polygon-Node.html) |  |
| All | [All](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/All-Node.html) |  |
| Any | [Any](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Any-Node.html) |  |
| Is Infinite | [Is Infinite](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Is-Infinite-Node.html) | スカラー入力に変更 |
| Is NaN | [Is NaN](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Is-NaN-Node.html) | スカラー入力に変更 |
| And | [And](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/And-Node.html) |  |
| Nand | [Nand](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Nand-Node.html) |  |
| Or | [Or](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Or-Node.html) |  |
| Not | [Not](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Not-Node.html) |  |
| Comparison | [Comparison](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Comparison-Node.html) |  |
| Flipbook | [Flipbook](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Flipbook-Node.html) | 反転をノード設定に変更。幅・高さの既定値とTileの式を調整 |
| Radial Shear | [Radial Shear](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Radial-Shear-Node.html) |  |
| Spherize | [Spherize](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Spherize-Node.html) |  |
| Twirl | [Twirl](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Twirl-Node.html) |  |
| Triplanar | [Triplanar](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Triplanar-Node.html) |  |
| Parallax Mapping | [Parallax Mapping](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Parallax-Mapping-Node.html) |  |
| Parallax Occlusion Mapping | [Parallax Occlusion Mapping](https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Parallax-Occlusion-Mapping-Node.html) |  |
