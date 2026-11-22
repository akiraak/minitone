# ヘッドホンのイコライザーアプリの「スピーチ」「ボーカル」の設定が、なぜその形なのか

## 目的・背景

2026-11-22 にユーザーが指示した。ヘッドホンのイコライザーアプリで「スピーチ」や「ボーカル」の設定を選ぶと、400 Hz、1 kHz、6.3 kHz が上がり、2.5 kHz はそれらより下がっている。なぜその形なのかを調べる。

MiniTone の MID は 2 kHz を中心に上げ下げする（「声の聞き取りに効く帯域」として 2026-11-20 に決めた。[経緯](three-band-tone.md)）。メーカーの設定が 2.5 kHz を下げているなら、この決め方と食い違って見える。

この文書は調査だけ。コードは変えない。

## 対応方針

1. どのアプリの設定かを特定し、各バンドの値を確かめる（バンドの並びが 400、1 k、2.5 k、6.3 k、16 k なら Sony のアプリ）。
2. その形になる理由を調べる（メーカーの説明、声の成分の周波数、耳の感度、ヘッドホンの特性）。
3. MiniTone の MID（2 kHz）の決め方に影響するかをまとめる。

## 影響範囲

この文書と `TODO.md` だけ。

## テスト方針

調査なので、テストは無い。出どころを書く。

## 調べたこと（2026-11-22）

ウェブで調べた。**メーカーは、プリセットの各バンドの値も、その形にした理由も公開していない。** 下の「理由」は、メーカーの説明、声と耳についての研究、フィルタの計算からの推測で、メーカーに確かめたものではない。

### どのアプリか

バンドの並び（400 Hz、1 kHz、2.5 kHz、6.3 kHz、16 kHz と Clear Bass）は、Sony のアプリ（Headphones Connect、いまの名前は Sound Connect）のもの。ユーザーの WH-CH720N もこのアプリを使う。各バンドは -10〜+10 の段階。

Sony の説明は、次の 2 つだけ。

- Vocal: 楽器より歌詞に集中する。ほかの音に邪魔されずに声を聞く。
- Speech: 声を持ち上げる。ポッドキャストやスポーツの実況向け。

プリセットの各バンドの数字は、Sony の案内にも、探した範囲の記事やフォーラムにも無かった。この文書は、ユーザーが見た形（400 Hz、1 kHz、6.3 kHz が上がり、2.5 kHz はそれらより低い）をもとにしている。

### 理由として考えられること

1. **隣のバンドが 2.5 kHz も持ち上げる。** バンドは 5 つしかなく、1 つが広い範囲に効く。1 kHz と 6.3 kHz を上げると、あいだの 2.5 kHz も一緒に上がる。試しに、400 Hz、1 kHz、6.3 kHz だけを +6 dB にして計算すると（山のフィルタ、Q は 0.7〜1.4 と仮定。Sony の実際の Q は分からない）、2.5 kHz は +1.3〜+4 dB 上がる。つまり、スライダーが低くても、2.5 kHz の音は下がっていないことが多い。3 つとも同じ高さにすると、まんなかが上がりすぎる。
2. **耳は 2〜4 kHz にいちばん敏感で、ヘッドホンはもともとそこが強い。** 耳の穴の共鳴で 3 kHz の辺りは大きく聞こえ、ヘッドホンの音作りの目標もそこに山を持つ。ここをさらに上げると、きつい、鼻にかかった音になり、聞き疲れする（2〜4 kHz を強くした目標の音が「きつい」と評価された調査がある）。長く聞く声（ポッドキャスト）のプリセットで、ここを控えるのは筋が通る。
3. **声の「太さ」と「歯切れ」は、2.5 kHz の両側にある。** 母音と声の本体は 1 kHz の少し上まで（400 Hz、1 kHz のバンド）。子音、特にサ行やタ行の歯切れは、もっと上（6.3 kHz のバンド）。両方を上げると、声が大きく、はっきり聞こえる。
4. **2.5 kHz は、楽器の「アタック」の帯域でもある（Vocal の場合）。** Sony 自身の説明では、2.5 kHz を上げると、ギターや低い音のピアノのアタックが増える。歌を前に出したい Vocal で、ここを同じだけ上げると、楽器も一緒に前に出る。

どれか 1 つではなく、合わさっていると見るのが自然。いちばん効いているのは、おそらく 1 と 2。

### MiniTone の MID（2 kHz）との関係

食い違ってはいない。

- 研究では、声の聞き取りにいちばん効くのは 500 Hz〜4 kHz で、特に 2 kHz の辺り。MID を 2 kHz に置いた決め方（[経緯](three-band-tone.md)）は、これに合っている。
- Sony のプリセットは「5 つのバンドで、声を太く、歯切れよく、きつくならないように」作った形。MiniTone は中音のツマミが 1 つ（Q 0.7 で、およそ 1〜4 kHz に効く）なので、同じ形は作れないし、まんなかに置くのがよい。
- Sony の形に近づけたいときは、MID を少し上げ、TREBLE も少し上げる。
- 「MID を上げすぎるときつくなる」ことは、前の調査でも分かっている。Sony が 2.5 kHz を控えているのは、同じことの表れ。

**MiniTone は変えなくてよい。**

### 残っていること

- プリセットの実際の数字（Speech と Vocal の 5 つのバンドと Clear Bass）が分かれば、合わせた曲線を計算して、1 の推測を確かめられる。

### 出どころ

- Sony のバンドとプリセットの説明: [Tuning sound with the Equalizer](https://www.sony.co.uk/electronics/support/articles/00286844)、[Sony のイコライザーの案内](https://experience.sony-asia.com/sg/home/exploredetail/527)、[自分好みの音質でヘッドホンを楽しむ方法](https://support.sony.jp/electronics/support/articles/00364292)、[Headphones Connect の活用](https://www.sony.jp/support/headphone/howto/wi-c100/hpc.html)
- 耳の感度とヘッドホンの 3 kHz の山: [SoundGuys の目標の曲線](https://www.soundguys.com/the-house-curve-how-we-make-our-target-headphone-responses-54290/)、[Acoustics Today（2〜4 kHz を強くした目標の評価）](https://acousticstoday.org/issues/2022AT/Spring2022/files/basic-html/page60.html)、[Acoustics Today（耳の感度、4 kHz から上の声）](https://acousticstoday.org/wp-content/uploads/2023/09/Extended-High-Frequency-in-Hearing-and-Speech1-Ewa-Jacewicz-Joshua-M.-Alexander-and-Robert-A.-Fox.pdf)
- 声の聞き取りに効く帯域: [NIH の論文](https://pmc.ncbi.nlm.nih.gov/articles/PMC3427368)、[母音と子音の周波数](https://www.csun.edu/~vcoao0el/de361/de361s71_folder/tsld004.htm)
