/*
 * PHOSPHOR player library: song memory, .phs load/save, the sequencer and the XSound note builder.
 * See phplay.h for the API and docs/TRACKER.md for the format and the effects.
 *
 * How a note becomes sound: PLAY renders a whole note at once and there is no note-off, so a note's length
 * is decided when it starts. A GATE instrument lasts until the next event on its channel: the player looks
 * ahead through the song (following speed/tempo changes, breaks and jumps) to find it. Effects that change
 * a note while it plays (arpeggio, ratchet, glide) are made of several short PLAYs ("segments").
 * There are no floats in this C: XSound's IEEE fields are built with a tiny integer soft-float.
 */

#include "phplay.h"

PhPlayer ph;

/* 440 Hz * 2^(c / 1200) in mHz for c = 0..1199 cents above A, and 10^6 * ln(1 + k / 512): the PLAY volume
   for a peak of k / 256 on a +-1 wave (docs/SOUND.md: peak = 2 x wave peak x (e^volume - 1)) */
static const int ph_cents_mhz[1200] =
{
    440000, 440254, 440509, 440763, 441018, 441273, 441528, 441783, 442038, 442293, 442549, 442805,
    443060, 443316, 443573, 443829, 444085, 444342, 444599, 444856, 445113, 445370, 445627, 445885,
    446142, 446400, 446658, 446916, 447174, 447433, 447691, 447950, 448209, 448468, 448727, 448986,
    449245, 449505, 449765, 450024, 450285, 450545, 450805, 451065, 451326, 451587, 451848, 452109,
    452370, 452631, 452893, 453155, 453416, 453678, 453941, 454203, 454465, 454728, 454991, 455254,
    455517, 455780, 456043, 456307, 456570, 456834, 457098, 457362, 457626, 457891, 458155, 458420,
    458685, 458950, 459215, 459480, 459746, 460012, 460277, 460543, 460809, 461076, 461342, 461609,
    461875, 462142, 462409, 462676, 462944, 463211, 463479, 463747, 464015, 464283, 464551, 464819,
    465088, 465357, 465626, 465895, 466164, 466433, 466703, 466972, 467242, 467512, 467782, 468052,
    468323, 468593, 468864, 469135, 469406, 469677, 469949, 470220, 470492, 470764, 471036, 471308,
    471580, 471853, 472125, 472398, 472671, 472944, 473218, 473491, 473765, 474038, 474312, 474586,
    474860, 475135, 475409, 475684, 475959, 476234, 476509, 476784, 477060, 477335, 477611, 477887,
    478163, 478440, 478716, 478993, 479269, 479546, 479823, 480101, 480378, 480656, 480933, 481211,
    481489, 481767, 482046, 482324, 482603, 482882, 483161, 483440, 483719, 483999, 484278, 484558,
    484838, 485118, 485399, 485679, 485960, 486241, 486521, 486803, 487084, 487365, 487647, 487929,
    488211, 488493, 488775, 489057, 489340, 489623, 489906, 490189, 490472, 490755, 491039, 491322,
    491606, 491890, 492175, 492459, 492744, 493028, 493313, 493598, 493883, 494169, 494454, 494740,
    495026, 495312, 495598, 495884, 496171, 496457, 496744, 497031, 497319, 497606, 497893, 498181,
    498469, 498757, 499045, 499333, 499622, 499911, 500199, 500488, 500778, 501067, 501357, 501646,
    501936, 502226, 502516, 502807, 503097, 503388, 503679, 503970, 504261, 504552, 504844, 505135,
    505427, 505719, 506012, 506304, 506596, 506889, 507182, 507475, 507768, 508062, 508355, 508649,
    508943, 509237, 509531, 509825, 510120, 510415, 510710, 511005, 511300, 511595, 511891, 512187,
    512483, 512779, 513075, 513372, 513668, 513965, 514262, 514559, 514856, 515154, 515452, 515749,
    516047, 516346, 516644, 516942, 517241, 517540, 517839, 518138, 518438, 518737, 519037, 519337,
    519637, 519937, 520237, 520538, 520839, 521140, 521441, 521742, 522044, 522345, 522647, 522949,
    523251, 523553, 523856, 524159, 524461, 524765, 525068, 525371, 525675, 525978, 526282, 526586,
    526891, 527195, 527500, 527804, 528109, 528415, 528720, 529025, 529331, 529637, 529943, 530249,
    530555, 530862, 531169, 531476, 531783, 532090, 532397, 532705, 533013, 533321, 533629, 533937,
    534246, 534554, 534863, 535172, 535482, 535791, 536101, 536410, 536720, 537030, 537341, 537651,
    537962, 538273, 538584, 538895, 539206, 539518, 539829, 540141, 540453, 540766, 541078, 541391,
    541704, 542017, 542330, 542643, 542957, 543270, 543584, 543898, 544213, 544527, 544842, 545156,
    545471, 545787, 546102, 546417, 546733, 547049, 547365, 547681, 547998, 548314, 548631, 548948,
    549265, 549583, 549900, 550218, 550536, 550854, 551172, 551491, 551809, 552128, 552447, 552767,
    553086, 553405, 553725, 554045, 554365, 554686, 555006, 555327, 555648, 555969, 556290, 556611,
    556933, 557255, 557577, 557899, 558221, 558544, 558866, 559189, 559512, 559836, 560159, 560483,
    560807, 561131, 561455, 561779, 562104, 562429, 562754, 563079, 563404, 563730, 564055, 564381,
    564707, 565034, 565360, 565687, 566014, 566341, 566668, 566995, 567323, 567651, 567979, 568307,
    568635, 568964, 569293, 569621, 569951, 570280, 570609, 570939, 571269, 571599, 571929, 572260,
    572590, 572921, 573252, 573584, 573915, 574247, 574578, 574910, 575242, 575575, 575907, 576240,
    576573, 576906, 577240, 577573, 577907, 578241, 578575, 578909, 579244, 579578, 579913, 580248,
    580583, 580919, 581255, 581590, 581926, 582263, 582599, 582936, 583273, 583610, 583947, 584284,
    584622, 584960, 585298, 585636, 585974, 586313, 586651, 586990, 587330, 587669, 588008, 588348,
    588688, 589028, 589369, 589709, 590050, 590391, 590732, 591073, 591415, 591756, 592098, 592440,
    592783, 593125, 593468, 593811, 594154, 594497, 594841, 595184, 595528, 595872, 596217, 596561,
    596906, 597251, 597596, 597941, 598287, 598632, 598978, 599324, 599671, 600017, 600364, 600711,
    601058, 601405, 601752, 602100, 602448, 602796, 603144, 603493, 603842, 604191, 604540, 604889,
    605238, 605588, 605938, 606288, 606638, 606989, 607340, 607691, 608042, 608393, 608745, 609096,
    609448, 609800, 610153, 610505, 610858, 611211, 611564, 611917, 612271, 612625, 612979, 613333,
    613687, 614042, 614397, 614752, 615107, 615462, 615818, 616174, 616530, 616886, 617242, 617599,
    617956, 618313, 618670, 619028, 619385, 619743, 620101, 620459, 620818, 621177, 621536, 621895,
    622254, 622613, 622973, 623333, 623693, 624054, 624414, 624775, 625136, 625497, 625859, 626220,
    626582, 626944, 627306, 627669, 628031, 628394, 628757, 629121, 629484, 629848, 630212, 630576,
    630940, 631305, 631670, 632035, 632400, 632765, 633131, 633497, 633863, 634229, 634595, 634962,
    635329, 635696, 636063, 636431, 636798, 637166, 637535, 637903, 638271, 638640, 639009, 639378,
    639748, 640118, 640487, 640857, 641228, 641598, 641969, 642340, 642711, 643082, 643454, 643826,
    644198, 644570, 644942, 645315, 645688, 646061, 646434, 646808, 647181, 647555, 647930, 648304,
    648678, 649053, 649428, 649804, 650179, 650555, 650931, 651307, 651683, 652059, 652436, 652813,
    653190, 653568, 653945, 654323, 654701, 655080, 655458, 655837, 656216, 656595, 656974, 657354,
    657734, 658114, 658494, 658874, 659255, 659636, 660017, 660399, 660780, 661162, 661544, 661926,
    662309, 662691, 663074, 663457, 663841, 664224, 664608, 664992, 665376, 665761, 666145, 666530,
    666915, 667301, 667686, 668072, 668458, 668844, 669231, 669617, 670004, 670391, 670779, 671166,
    671554, 671942, 672330, 672719, 673107, 673496, 673886, 674275, 674664, 675054, 675444, 675835,
    676225, 676616, 677007, 677398, 677789, 678181, 678573, 678965, 679357, 679750, 680142, 680535,
    680929, 681322, 681716, 682110, 682504, 682898, 683293, 683687, 684082, 684478, 684873, 685269,
    685665, 686061, 686457, 686854, 687251, 687648, 688045, 688443, 688841, 689239, 689637, 690035,
    690434, 690833, 691232, 691631, 692031, 692431, 692831, 693231, 693632, 694033, 694434, 694835,
    695236, 695638, 696040, 696442, 696845, 697247, 697650, 698053, 698456, 698860, 699264, 699668,
    700072, 700477, 700881, 701286, 701691, 702097, 702503, 702908, 703315, 703721, 704128, 704534,
    704941, 705349, 705756, 706164, 706572, 706980, 707389, 707798, 708207, 708616, 709025, 709435,
    709845, 710255, 710665, 711076, 711487, 711898, 712309, 712721, 713133, 713545, 713957, 714369,
    714782, 715195, 715608, 716022, 716436, 716849, 717264, 717678, 718093, 718508, 718923, 719338,
    719754, 720170, 720586, 721002, 721419, 721836, 722253, 722670, 723087, 723505, 723923, 724342,
    724760, 725179, 725598, 726017, 726437, 726856, 727276, 727696, 728117, 728538, 728959, 729380,
    729801, 730223, 730645, 731067, 731489, 731912, 732335, 732758, 733181, 733605, 734029, 734453,
    734877, 735302, 735727, 736152, 736577, 737003, 737429, 737855, 738281, 738708, 739134, 739562,
    739989, 740416, 740844, 741272, 741701, 742129, 742558, 742987, 743416, 743846, 744276, 744706,
    745136, 745566, 745997, 746428, 746859, 747291, 747723, 748155, 748587, 749020, 749452, 749885,
    750319, 750752, 751186, 751620, 752054, 752489, 752924, 753359, 753794, 754229, 754665, 755101,
    755538, 755974, 756411, 756848, 757285, 757723, 758161, 758599, 759037, 759476, 759914, 760353,
    760793, 761232, 761672, 762112, 762553, 762993, 763434, 763875, 764317, 764758, 765200, 765642,
    766084, 766527, 766970, 767413, 767857, 768300, 768744, 769188, 769633, 770077, 770522, 770968,
    771413, 771859, 772305, 772751, 773197, 773644, 774091, 774538, 774986, 775434, 775882, 776330,
    776779, 777227, 777677, 778126, 778575, 779025, 779475, 779926, 780376, 780827, 781278, 781730,
    782182, 782633, 783086, 783538, 783991, 784444, 784897, 785351, 785804, 786258, 786713, 787167,
    787622, 788077, 788532, 788988, 789444, 789900, 790356, 790813, 791270, 791727, 792185, 792642,
    793100, 793559, 794017, 794476, 794935, 795394, 795854, 796314, 796774, 797234, 797695, 798156,
    798617, 799078, 799540, 800002, 800464, 800927, 801389, 801852, 802316, 802779, 803243, 803707,
    804172, 804636, 805101, 805566, 806032, 806498, 806964, 807430, 807896, 808363, 808830, 809298,
    809765, 810233, 810701, 811170, 811638, 812107, 812576, 813046, 813516, 813986, 814456, 814927,
    815397, 815869, 816340, 816812, 817284, 817756, 818228, 818701, 819174, 819647, 820121, 820595,
    821069, 821543, 822018, 822493, 822968, 823444, 823920, 824396, 824872, 825349, 825825, 826303,
    826780, 827258, 827736, 828214, 828692, 829171, 829650, 830130, 830609, 831089, 831570, 832050,
    832531, 833012, 833493, 833975, 834457, 834939, 835421, 835904, 836387, 836870, 837354, 837837,
    838321, 838806, 839290, 839775, 840261, 840746, 841232, 841718, 842204, 842691, 843178, 843665,
    844152, 844640, 845128, 845616, 846105, 846594, 847083, 847573, 848062, 848552, 849043, 849533,
    850024, 850515, 851007, 851498, 851990, 852482, 852975, 853468, 853961, 854454, 854948, 855442,
    855936, 856431, 856926, 857421, 857916, 858412, 858908, 859404, 859901, 860398, 860895, 861392,
    861890, 862388, 862886, 863385, 863884, 864383, 864882, 865382, 865882, 866382, 866883, 867384,
    867885, 868386, 868888, 869390, 869892, 870395, 870898, 871401, 871905, 872408, 872912, 873417,
    873921, 874426, 874932, 875437, 875943, 876449, 876955, 877462, 877969, 878476, 878984, 879492,
};
static const int ph_ln1p[257] =
{
    0, 1951, 3899, 5842, 7782, 9718, 11651, 13579, 15504, 17425, 19343, 21257,
    23167, 25074, 26977, 28876, 30772, 32664, 34552, 36437, 38319, 40197, 42071, 43942,
    45810, 47673, 49534, 51391, 53245, 55095, 56941, 58785, 60625, 62461, 64294, 66124,
    67951, 69774, 71594, 73410, 75223, 77033, 78840, 80643, 82444, 84241, 86034, 87825,
    89612, 91396, 93177, 94955, 96730, 98501, 100269, 102035, 103797, 105556, 107312, 109065,
    110814, 112561, 114305, 116045, 117783, 119518, 121249, 122978, 124703, 126426, 128146, 129863,
    131576, 133287, 134995, 136700, 138402, 140102, 141798, 143491, 145182, 146870, 148555, 150237,
    151916, 153592, 155266, 156937, 158605, 160270, 161933, 163593, 165250, 166904, 168555, 170204,
    171850, 173494, 175134, 176772, 178408, 180040, 181670, 183298, 184922, 186544, 188164, 189781,
    191395, 193006, 194615, 196222, 197826, 199427, 201026, 202622, 204216, 205807, 207395, 208981,
    210565, 212146, 213724, 215300, 216874, 218445, 220014, 221580, 223144, 224705, 226264, 227820,
    229374, 230926, 232475, 234022, 235566, 237108, 238648, 240185, 241720, 243253, 244783, 246311,
    247836, 249359, 250880, 252399, 253915, 255429, 256941, 258450, 259958, 261462, 262965, 264465,
    265964, 267459, 268953, 270445, 271934, 273421, 274905, 276388, 277868, 279347, 280823, 282297,
    283768, 285238, 286705, 288170, 289633, 291094, 292553, 294010, 295464, 296917, 298367, 299815,
    301261, 302705, 304147, 305587, 307025, 308461, 309894, 311326, 312756, 314183, 315609, 317032,
    318454, 319873, 321291, 322706, 324119, 325531, 326940, 328348, 329753, 331157, 332558, 333958,
    335356, 336751, 338145, 339537, 340927, 342315, 343701, 345085, 346467, 347847, 349225, 350602,
    351976, 353349, 354720, 356089, 357456, 358821, 360184, 361546, 362905, 364263, 365619, 366973,
    368326, 369676, 371025, 372371, 373716, 375060, 376401, 377741, 379078, 380414, 381749, 383081,
    384412, 385741, 387068, 388393, 389717, 391039, 392359, 393677, 394994, 396309, 397622, 398933,
    400243, 401551, 402858, 404162, 405465,
};

/* ------------------------------------------------------------------------------------------ soft float */

/* One accumulator: value = phf_m * 2^phf_e (phf_m normalised to [2^30, 2^31)), sign apart. */
static unsigned int phf_m;
static int phf_e, phf_neg;

static void phf_norm(void)
{
    if (!phf_m) return;
    while (phf_m >= 0x80000000u) { phf_m >>= 1; phf_e++; }
    while (phf_m < 0x40000000u) { phf_m <<= 1; phf_e--; }
}

static void phf_set(int v)
{
    phf_neg = v < 0;
    phf_m = (unsigned int)(v < 0 ? -v : v);
    phf_e = 0;
    phf_norm();
}

/* multiply by k, |k| <= 65535 */
static void phf_mul(int k)
{
    unsigned int uk;
    if (k < 0) { phf_neg = !phf_neg; k = -k; }
    uk = (unsigned int)k;
    phf_m = (phf_m >> 16) * uk + (((phf_m & 0xFFFFu) * uk) >> 16);
    phf_e += 16;
    phf_norm();
}

/* divide by d > 0 */
static void phf_div(int d)
{
    unsigned int ud = (unsigned int)d, q, r;
    if (!phf_m) return;
    q = phf_m / ud;
    r = phf_m % ud;
    while (q < 0x40000000u)
    {
        r <<= 1;
        q <<= 1;
        phf_e--;
        if (r >= ud) { q |= 1; r -= ud; }
    }
    phf_m = q;
}

static unsigned int phf_bits(void)
{
    int e;
    unsigned int mant;
    if (!phf_m) return 0;
    e = phf_e + 30 + 127;
    mant = (phf_m + 64) >> 7;                       /* 24 bits with the implicit one, rounded */
    if (mant >= 0x1000000u) { mant >>= 1; e++; }
    if (e <= 0) return 0;
    if (e >= 255) { e = 254; mant = 0xFFFFFF; }
    return (phf_neg ? 0x80000000u : 0) | ((unsigned int)e << 23) | (mant & 0x7FFFFF);
}

static void ph_put32(unsigned char *p, unsigned int b)
{
    p[0] = (unsigned char)(b >> 24);
    p[1] = (unsigned char)(b >> 16);
    p[2] = (unsigned char)(b >> 8);
    p[3] = (unsigned char)b;
}

/* def[at] = num / den as an IEEE float (den > 0) */
static void ph_pf(unsigned char *def, int at, int num, int den)
{
    phf_set(num);
    phf_div(den);
    ph_put32(def + at, phf_bits());
}

/* ------------------------------------------------------------------------------------------ helpers */

static int ph_clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

int ph_wave_valid(int w) { return (w >= 0 && w <= 21) || (w >= 50 && w <= 52); }

int ph_tick_us(int bpm)
{
    if (bpm < 32) bpm = 32;
    return 2500000 / bpm;
}

unsigned char *ph_cell(PhSong *s, int pat, int row, int ch)
{
    return s->cells + (((pat * PH_MAX_ROWS) + row) * PH_CHANNELS + ch) * PH_CELL;
}

/* note 0 = C-0, 57 = A-4 (440 Hz) */
int ph_note_mhz(int note, int cents)
{
    int p = (note - 57) * 100 + cents, oct = 0, v;
    while (p < 0) { p += 1200; oct--; }
    while (p >= 1200) { p -= 1200; oct++; }
    v = ph_cents_mhz[p];
    if (oct > 4) oct = 4;
    if (oct < -12) oct = -12;
    return oct >= 0 ? v << oct : v >> -oct;
}

static int ph_pattern_at(PhSong *s, int order)
{
    int p = s->orders[order];
    return p < PH_MAX_PATTERNS ? p : 0;
}

/* the pattern playback reads at an order position (pattern mode loops ph.pattern) */
static int ph_play_pat(int order)
{
    return ph.state == PH_PATTERN ? ph.pattern : ph_pattern_at(ph.song, order);
}

/* ------------------------------------------------------------------------------------------ instruments */

void ph_inst_default(PhInst *in)
{
    memset(in, 0, sizeof(PhInst));
    in->f[PH_IF_WAVE] = 3;
    in->f[PH_IF_VOLUME] = 48;
    in->f[PH_IF_MODE] = PH_MODE_GATE;
    in->f[PH_IF_ATTACK] = 2;
    in->f[PH_IF_SUSTAIN] = 200;
    in->f[PH_IF_DECAY] = 60;
    in->f[PH_IF_LPF] = 1000;
    in->f[PH_IF_BITS] = 16;
    in->f[PH_IF_RATE] = 44100;
    in->f[PH_IF_MAXLEN] = 2000;
    in->dirty = 1;
}

/* The per-instrument part of the XSound definition (every section present: flags 0xFFFC).
   Offsets: 2 freq, 6 sustain, 10 volume, 14 wave, 15 attack, 19 decay, 23 punch, 27 limit, 31 ramp,
   35 dramp, 39 vib depth, 43 vib speed, 47 arp mod, 51 arp speed, 55 duty, 59 duty ramp, 63 repeat,
   67 flanger, 71 flanger ramp, 75 phaser, 79 phaser sweep, 83 lpf, 87 lpf ramp, 91 lpf resonance,
   95 hpf, 99 hpf ramp, 103 bit depth (byte), 104 sample rate: 108 bytes. */
static void ph_inst_build(PhInst *in)
{
    int *f = in->f;
    unsigned char *d = in->def;
    memset(d, 0, 108);
    d[0] = 0xFF;
    d[1] = 0xFC;
    d[14] = (unsigned char)(ph_wave_valid(f[PH_IF_WAVE]) ? f[PH_IF_WAVE] : 3);
    ph_pf(d, 23, f[PH_IF_PUNCH], 1000);
    ph_pf(d, 39, f[PH_IF_VIB_DEPTH], 1000);
    ph_pf(d, 43, f[PH_IF_VIB_SPEED], 1000);
    ph_pf(d, 47, f[PH_IF_ARP_MOD], 1000);
    ph_pf(d, 51, f[PH_IF_ARP_SPEED], 1000);
    ph_pf(d, 55, f[PH_IF_DUTY], 1000);
    ph_pf(d, 59, f[PH_IF_DUTY_RAMP], 1000);
    ph_pf(d, 63, f[PH_IF_REPEAT], 1000);
    ph_pf(d, 67, f[PH_IF_FLANGER], 1000);
    ph_pf(d, 71, f[PH_IF_FLANGER_RAMP], 1000);
    ph_pf(d, 75, f[PH_IF_PHASER], 1000);
    ph_pf(d, 79, f[PH_IF_PHASER_SWEEP], 1000);
    ph_pf(d, 83, f[PH_IF_LPF], 1000);
    ph_pf(d, 87, f[PH_IF_LPF_RAMP], 1000);
    ph_pf(d, 91, f[PH_IF_LPF_RES], 1000);
    ph_pf(d, 95, f[PH_IF_HPF], 1000);
    ph_pf(d, 99, f[PH_IF_HPF_RAMP], 1000);
    d[103] = (unsigned char)ph_clampi(f[PH_IF_BITS], 1, 16);
    ph_pf(d, 104, ph_clampi(f[PH_IF_RATE], 8000, 48000), 1);
    in->dirty = 0;
}

/* ------------------------------------------------------------------------------------------ voices */

static unsigned char ph_def[108];
static PhSong *ph_vsong;                /* song whose instruments ph_fire uses */
static unsigned int ph_t;               /* ms of the tick being processed */

static void ph_play_def(unsigned char *def)
{
    asm("LD BCD, (QRS + 1)\nPLAY BCD");
}

/* amplitude index 0..256 of a note: instrument x note x channel x master x song mix volumes */
static int ph_amp(PhSong *s, PhChan *k, int vol)
{
    int iv = k->inst ? s->inst[k->inst].f[PH_IF_VOLUME] : 0;
    return (iv * vol * k->chvol * ph.master * s->mix) >> 22;
}

/* Starts one PLAY for channel c. len: gate in ms (GATE instruments). from_mhz: glide start (0 = mhz).
   ramp_to/ramp_ms: pitch the note slides to in ramp_ms (0 = none). attack0: continuation segment. */
static void ph_fire(int c, int mhz, int amp, int len, int from_mhz, int ramp_to, int ramp_ms, int attack0, int force)
{
    PhChan *k = &ph.ch[c];
    PhInst *in;
    int *f, attack, sustain, decay, rate, start, slide, fx = k->fx, p = k->param, lim;
    unsigned char *d = ph_def;
    if (!k->inst || amp <= 0) return;
    in = &ph_vsong->inst[k->inst];
    if (in->dirty) ph_inst_build(in);
    f = in->f;
    memcpy(d, in->def, 108);
    rate = ph_clampi(f[PH_IF_RATE], 8000, 48000);
    if (len < 1) len = 1;

    attack = attack0 ? 0 : f[PH_IF_ATTACK];
    decay = f[PH_IF_DECAY];
    if (fx == 'R') decay = p * ph_tick_us(ph.bpm) / 1000;
    if (fx == 'K' && p) decay = 3;
    if (f[PH_IF_MODE] == PH_MODE_ONESHOT) sustain = f[PH_IF_SUSTAIN];
    else
    {
        if (attack > len) attack = len;
        sustain = len - attack;
    }
    if (attack + sustain + decay <= 0) sustain = 1;

    start = from_mhz > 0 ? from_mhz : mhz;
    ph_pf(d, 2, start, 1000);
    ph_pf(d, 6, sustain, 1000);
    ph_pf(d, 10, ph_ln1p[ph_clampi(amp, 0, 256)], 1000000);
    ph_pf(d, 15, attack, 1000);
    ph_pf(d, 19, decay, 1000);
    if (fx == 'X' && ph_wave_valid(p)) d[14] = (unsigned char)p;

    /* cut-off: the sound ends when its pitch falls below this per mille of the note (0 = never) */
    lim = f[PH_IF_LIMIT] ? (mhz / 1000) * f[PH_IF_LIMIT] : 0;
    if (ramp_to > 0 && ramp_to < lim) lim = 0;                     /* a slide down must not cut itself */
    ph_pf(d, 27, lim, 1000);

    /* pitch ramp in mHz per second: the instrument's slide plus the effect's slide, then per sample */
    slide = (start / 100) * f[PH_IF_SLIDE] / 10;
    if (ramp_to > 0 && ramp_ms > 0) slide += ((ramp_to - start) * 10 / ramp_ms) * 100;
    phf_set(slide); phf_div(1000); phf_div(rate);
    ph_put32(d + 31, phf_bits());
    phf_set((start / 100) * f[PH_IF_DSLIDE] / 10); phf_div(1000); phf_div(rate); phf_div(rate);
    ph_put32(d + 35, phf_bits());

    if (fx == 'H') { ph_pf(d, 39, p & 15, 150); ph_pf(d, 43, p >> 4, 30); }   /* depth up to 0.1, speed up to 0.5 */
    if (fx == 'W') ph_pf(d, 55, p, 255);
    if (fx == 'Z') ph_pf(d, 83, p, 255);
    if (fx == 'Y') ph_pf(d, 95, p, 255);

    if (!k->mute || force) ph_play_def(d);

    k->v_start = ph_t;
    k->v_attack = attack;
    k->v_hold = sustain;
    k->v_release = decay;
    k->v_amp = k->mute && !force ? 0 : amp;
    k->v_wave = d[14];
    k->v_hz = start / 1000;
    k->v_hits++;
}

/* ------------------------------------------------------------------------------------------ sequencer */

/* Moves (o, r) to the row played after it, given that row's pending jump (jo, jr). Returns 0 when a
   non-looping song ends there. */
static int ph_advance(int *o, int *r, int jo, int jr)
{
    PhSong *s = ph.song;
    if (ph.state == PH_PATTERN)
    {
        if (++*r >= s->plen[ph.pattern]) *r = 0;
        return 1;
    }
    if (jo >= 0 || jr >= 0)
    {
        *o = jo >= 0 ? jo : *o + 1;
        *r = jr >= 0 ? jr : 0;
    }
    else if (++*r >= s->plen[ph_play_pat(*o)])
    {
        *r = 0;
        ++*o;
    }
    if (*o >= s->order_count)
    {
        if (!ph.loop) return 0;
        *o = s->restart < s->order_count ? s->restart : 0;
    }
    if (*r >= s->plen[ph_play_pat(*o)]) *r = 0;
    return 1;
}

/* Scans a row's global effects: A speed, T tempo, B jump, C break */
static void ph_row_globals(unsigned char *row, int *speed, int *bpm, int *jo, int *jr)
{
    int c, fx, p;
    *jo = -1;
    *jr = -1;
    for (c = 0; c < PH_CHANNELS; c++, row += PH_CELL)
    {
        fx = row[3];
        if (!fx) continue;
        p = row[4];
        if (fx == 'A' && p > 0) *speed = p > 31 ? 31 : p;
        else if (fx == 'T' && p >= 32) *bpm = p;
        else if (fx == 'B') *jo = p;
        else if (fx == 'C') *jr = p;
    }
}

/* Length in ms of a GATE note starting at tick 'from' of the current row on channel ch: until the next
   note, OFF or CUT on that channel (its delay included), capped at maxlen. */
static int ph_gate(int ch, int from, int maxlen)
{
    PhSong *s = ph.song;
    int o = ph.order, r = ph.row, speed = ph.speed, bpm = ph.bpm, jo = ph.jump_order, jr = ph.jump_row;
    int n, us = ph_tick_us(bpm), cap = maxlen * 1000, total = (speed - from) * us;
    unsigned char *row, *cell;
    if (total < us) total = us;
    for (n = 0; n < 256 && total < cap; n++)
    {
        if (!ph_advance(&o, &r, jo, jr)) break;
        row = ph_cell(s, ph_play_pat(o), r, 0);
        ph_row_globals(row, &speed, &bpm, &jo, &jr);
        us = ph_tick_us(bpm);
        cell = row + ch * PH_CELL;
        if (cell[0])
        {
            if (cell[3] == 'D' && cell[4] < speed) total += cell[4] * us;
            break;
        }
        total += speed * us;
    }
    total /= 1000;
    return total < maxlen ? total : maxlen;
}

/* A cell takes effect on channel c at tick 'tick' of the current row */
static void ph_start(int c, unsigned char *cell, int tick)
{
    PhSong *s = ph.song;
    PhChan *k = &ph.ch[c];
    PhInst *in;
    int note = cell[0], inst = cell[1], vol = cell[2], fx = cell[3], p = cell[4];
    int us = ph_tick_us(ph.bpm), tms = us / 1000, gate, mhz, amp, cents, len, g;

    if (fx == 'M') k->chvol = p > 64 ? 64 : p;
    if (inst >= 1 && inst <= PH_MAX_INST)
    {
        k->inst = inst;
        k->vol = s->inst[inst].f[PH_IF_VOLUME];
    }
    if (vol != PH_NO_VOL) k->vol = vol > 64 ? 64 : vol;
    if (!note) return;
    if (note == PH_NOTE_OFF || note == PH_NOTE_CUT) { k->seg = 0; k->gate_end = ph_t; return; }
    if (note > PH_NOTES || !k->inst) return;

    in = &s->inst[k->inst];
    k->note = note - 1;
    k->fx = fx;
    k->param = p;
    if (fx == 'L' && p) gate = p * us / 1000;
    else gate = ph_gate(c, tick, in->f[PH_IF_MAXLEN]);
    if (fx == 'K' && p && p * us / 1000 < gate) gate = p * us / 1000;
    if (gate < 1) gate = 1;
    k->gate_end = ph_t + gate;

    cents = in->f[PH_IF_FINETUNE] + (fx == 'N' ? p - 128 : 0);
    mhz = ph_note_mhz(k->note + in->f[PH_IF_TRANSPOSE], cents);
    amp = ph_amp(s, k, k->vol);
    k->seg = 0;
    k->seg_t0 = ph.ticks;
    k->seg_step = 0;
    ph_vsong = s;

    if (fx == 'J' && p)
    {
        k->seg = 1;
        k->seg_a = p >> 4;
        k->seg_b = p & 15;
        k->seg_vol = amp;
        ph_fire(c, mhz, amp, tms < gate ? tms : gate, 0, 0, 0, 0, 0);
    }
    else if (fx == 'Q' && (p & 15))
    {
        k->seg = 2;
        k->seg_a = p & 15;
        k->seg_b = p >> 4;
        k->seg_vol = amp;
        k->seg_rowlen = ph.speed - tick;
        len = k->seg_a < k->seg_rowlen ? k->seg_a * us / 1000 : gate;
        ph_fire(c, mhz, amp, len < gate ? len : gate, 0, 0, 0, 0, 0);
    }
    else if (fx == 'G' && k->freq_mhz > 0 && k->freq_mhz != mhz)
    {
        g = (p ? p : ph.speed) * us / 1000;
        if (g >= gate) ph_fire(c, mhz, amp, gate, k->freq_mhz, mhz, gate, 0, 0);
        else
        {
            k->seg = 3;
            k->seg_a = p ? p : ph.speed;
            k->seg_vol = amp;
            k->target_mhz = mhz;
            ph_fire(c, mhz, amp, g, k->freq_mhz, mhz, g, 0, 0);
        }
    }
    else if ((fx == 'E' || fx == 'F') && p)
    {
        int to = ph_note_mhz(k->note + in->f[PH_IF_TRANSPOSE] + (fx == 'F' ? p : -p), cents);
        ph_fire(c, mhz, amp, gate, 0, to, gate, 0, 0);
    }
    else ph_fire(c, mhz, amp, gate, 0, 0, 0, 0, 0);
    k->freq_mhz = mhz;
    k->target_mhz = mhz;
}

/* Segments of notes that change while they sound: arpeggio steps, ratchet hits, the glide's held part */
static void ph_segments(void)
{
    int c, age, left, len, off, us = ph_tick_us(ph.bpm), tms = us / 1000;
    PhChan *k;
    PhInst *in;
    ph_vsong = ph.song;
    for (c = 0; c < PH_CHANNELS; c++)
    {
        k = &ph.ch[c];
        if (!k->seg) continue;
        age = ph.ticks - k->seg_t0;
        if (age <= 0) continue;
        left = (int)(k->gate_end - ph_t);
        if (left <= 0) { k->seg = 0; continue; }
        in = &ph.song->inst[k->inst];
        if (k->seg == 1)
        {
            k->seg_step = (k->seg_step + 1) % 3;
            off = k->seg_step == 0 ? 0 : k->seg_step == 1 ? k->seg_a : k->seg_b;
            ph_fire(c, ph_note_mhz(k->note + off + in->f[PH_IF_TRANSPOSE], in->f[PH_IF_FINETUNE]), k->seg_vol,
                    tms < left ? tms : left, 0, 0, 0, 0, 0);
        }
        else if (k->seg == 2)
        {
            if (age >= k->seg_rowlen) { k->seg = 0; continue; }
            if (age % k->seg_a) continue;
            k->seg_vol -= k->seg_b * 8;
            if (k->seg_vol < 0) k->seg_vol = 0;
            len = age + k->seg_a < k->seg_rowlen ? k->seg_a * us / 1000 : left;
            ph_fire(c, k->freq_mhz, k->seg_vol, len < left ? len : left, 0, 0, 0, 0, 0);
        }
        else if (k->seg == 3 && age >= k->seg_a)
        {
            k->seg = 0;
            ph_fire(c, k->target_mhz, k->seg_vol, left, 0, 0, 0, 1, 0);
        }
    }
}

static void ph_row(void)
{
    PhSong *s = ph.song;
    unsigned char *row = ph_cell(s, ph_play_pat(ph.order), ph.row, 0), *cell;
    int c, us;
    PhChan *k;
    ph.row_ms = ph_t;
    ph.row_count++;
    ph_row_globals(row, &ph.speed, &ph.bpm, &ph.jump_order, &ph.jump_row);
    if (ph.state == PH_PATTERN) { ph.jump_order = -1; ph.jump_row = -1; }
    us = ph_tick_us(ph.bpm);
    for (c = 0; c < PH_CHANNELS; c++)
    {
        cell = row + c * PH_CELL;
        k = &ph.ch[c];
        k->delay_tick = -1;
        if (cell[3] == 'D' && cell[4] > 0 && cell[4] < ph.speed && (cell[0] || cell[1]))
        {
            k->delay_tick = cell[4];
            memcpy(k->delayed, cell, PH_CELL);
            if (cell[0]) k->seg = 0;
            continue;
        }
        if (cell[0] || cell[1] || cell[2] != PH_NO_VOL || cell[3]) ph_start(c, cell, 0);
    }
}

static void ph_tick(void)
{
    int c, o;
    PhChan *k;
    ph_t = ph.next_ms;
    if (ph.tick == 0) ph_row();
    ph_segments();
    for (c = 0; c < PH_CHANNELS; c++)
    {
        k = &ph.ch[c];
        if (k->delay_tick == ph.tick) { k->delay_tick = -1; ph_start(c, k->delayed, ph.tick); }
    }
    ph.ticks++;
    if (++ph.tick >= ph.speed)
    {
        ph.tick = 0;
        o = ph.order;
        if (!ph_advance(&ph.order, &ph.row, ph.jump_order, ph.jump_row)) ph.state = PH_STOPPED;
        else if (ph.state == PH_SONG)
        {
            ph.pattern = ph_pattern_at(ph.song, ph.order);
            if (ph.order < o || (ph.order == o && ph.row == 0)) ph.loops++;    /* went backwards: wrapped or jumped back */
        }
    }
}

void ph_update(void)
{
    unsigned int now;
    int guard = 0;
    if (ph.state == PH_STOPPED) return;
    now = c93_millis();
    while ((int)(now - ph.next_ms) >= 0)
    {
        if (++guard > 8) { ph.next_ms = now + 1; ph.next_us = 0; break; }   /* fell far behind: resync */
        ph_tick();
        if (ph.state == PH_STOPPED) return;
        ph.next_us += ph_tick_us(ph.bpm);
        ph.next_ms += ph.next_us / 1000;
        ph.next_us %= 1000;
    }
}

static void ph_start_at(PhSong *s, int state, int order, int row)
{
    int c, m;
    ph.song = s;
    ph.state = PH_STOPPED;
    if (s->order_count < 1) return;
    ph.order = ph_clampi(order, 0, s->order_count - 1);
    if (state != PH_PATTERN) ph.pattern = ph_pattern_at(s, ph.order);
    ph.row = ph_clampi(row, 0, s->plen[ph.pattern] - 1);
    ph.tick = 0;
    ph.speed = ph_clampi(s->speed, 1, 31);
    ph.bpm = ph_clampi(s->bpm, 32, 255);
    ph.loops = 0;
    ph.row_count = 0;
    ph.ticks = 0;
    ph.jump_order = ph.jump_row = -1;
    for (c = 0; c < PH_CHANNELS; c++)
    {
        m = ph.ch[c].mute;
        memset(&ph.ch[c], 0, sizeof(PhChan));
        ph.ch[c].mute = m;
        ph.ch[c].chvol = 64;
        ph.ch[c].delay_tick = -1;
    }
    ph.next_ms = c93_millis();
    ph.next_us = 0;
    ph.state = state;
}

void ph_play(PhSong *s, int order) { ph_start_at(s, PH_SONG, order, 0); }
void ph_play_from(PhSong *s, int order, int row) { ph_start_at(s, PH_SONG, order, row); }
void ph_play_pattern(PhSong *s, int pattern, int row)
{
    ph.pattern = ph_clampi(pattern, 0, PH_MAX_PATTERNS - 1);
    ph_start_at(s, PH_PATTERN, 0, row);
}

void ph_stop(void)
{
    int c;
    ph.state = PH_STOPPED;
    for (c = 0; c < PH_CHANNELS; c++) { ph.ch[c].seg = 0; ph.ch[c].delay_tick = -1; }
}

void ph_mute(int ch, int on)
{
    if (ch >= 0 && ch < PH_CHANNELS) ph.ch[ch].mute = on;
}

void ph_note(PhSong *s, int inst, int note, int vol, int len_ms, int ch)
{
    PhChan *k;
    PhInst *in;
    if (inst < 1 || inst > PH_MAX_INST || note < 0 || note >= PH_NOTES) return;
    ch = ph_clampi(ch, 0, PH_CHANNELS - 1);
    k = &ph.ch[ch];
    in = &s->inst[inst];
    if (ph.state == PH_STOPPED) { k->seg = 0; k->chvol = k->chvol ? k->chvol : 64; }
    k->inst = inst;
    k->fx = 0;
    k->param = 0;
    ph_vsong = s;
    ph_t = c93_millis();
    if (!ph.song) ph.song = s;
    ph_fire(ch, ph_note_mhz(note + in->f[PH_IF_TRANSPOSE], in->f[PH_IF_FINETUNE]), ph_amp(s, k, vol), len_ms, 0, 0, 0, 0, 1);
}

int ph_level(PhChan *c, unsigned int now)
{
    int t = (int)(now - c->v_start);
    if (t < 0 || c->v_amp <= 0) return 0;
    if (t < c->v_attack) return c->v_amp * t / c->v_attack;
    t -= c->v_attack;
    if (t < c->v_hold) return c->v_amp;
    t -= c->v_hold;
    if (t < c->v_release) return c->v_amp - c->v_amp * t / c->v_release;
    return 0;
}

/* ------------------------------------------------------------------------------------------ song memory */

void ph_init(void)
{
    int c;
    memset(&ph, 0, sizeof(PhPlayer));
    ph.master = 64;
    ph.loop = 1;
    for (c = 0; c < PH_CHANNELS; c++) { ph.ch[c].chvol = 64; ph.ch[c].delay_tick = -1; }
}

static void ph_clear_cells(PhSong *s)
{
    unsigned char *p = s->cells;
    int n = PH_MAX_PATTERNS * PH_MAX_ROWS * PH_CHANNELS;
    c93_fill(p, 0, n * PH_CELL);
    while (n--) { p[2] = PH_NO_VOL; p += PH_CELL; }
}

void ph_song_init(PhSong *s)
{
    int i;
    unsigned char *cells = s->cells;
    memset(s, 0, sizeof(PhSong));
    s->cells = cells ? cells : (unsigned char *)malloc(PH_MAX_PATTERNS * PH_MAX_ROWS * PH_CHANNELS * PH_CELL);
    ph_clear_cells(s);
    strcpy(s->title, "UNTITLED");
    s->speed = 6;
    s->bpm = 125;
    s->mix = 32;
    s->order_count = 1;
    s->beat = 4;
    s->bar = 16;
    for (i = 0; i < PH_MAX_PATTERNS; i++) s->plen[i] = 64;
    for (i = 0; i <= PH_MAX_INST; i++) ph_inst_default(&s->inst[i]);
}

/* ------------------------------------------------------------------------------------------ files */

static unsigned char *ph_io;            /* file buffer, allocated once */
#define PH_IO_SIZE 800000

static unsigned char *ph_iobuf(void)
{
    if (!ph_io) ph_io = (unsigned char *)malloc(PH_IO_SIZE);
    return ph_io;
}

static int ph_inst_used(PhSong *s, int i)
{
    PhInst def;
    int p, r, c, o;
    if (s->inst[i].name[0]) return 1;
    ph_inst_default(&def);
    if (memcmp(def.f, s->inst[i].f, sizeof(def.f))) return 1;
    for (o = 0; o < s->order_count; o++)
    {
        p = ph_pattern_at(s, o);
        for (r = 0; r < s->plen[p]; r++)
            for (c = 0; c < PH_CHANNELS; c++)
                if (ph_cell(s, p, r, c)[1] == i) return 1;
    }
    return 0;
}

static int ph_pattern_used(PhSong *s, int p)
{
    int i, n = PH_MAX_ROWS * PH_CHANNELS;
    unsigned char *c = ph_cell(s, p, 0, 0);
    if (s->plen[p] != 64) return 1;
    for (i = 0; i < s->order_count; i++) if (s->orders[i] == p) return 1;
    for (i = 0; i < n; i++, c += PH_CELL) if (c[0] || c[1] || c[2] != PH_NO_VOL || c[3] || c[4]) return 1;
    return 0;
}

int ph_save(PhSong *s, const char *path)
{
    unsigned char *b = ph_iobuf(), *cell;
    int at, i, k, r, c, np = 0, ni = 0, m;
    memset(b, 0, 80);
    b[0] = 'P'; b[1] = 'H'; b[2] = 'O'; b[3] = 'S';
    b[4] = PH_FILE_VERSION;
    b[5] = PH_CHANNELS;
    b[6] = (unsigned char)s->speed;
    b[7] = (unsigned char)s->bpm;
    b[8] = (unsigned char)s->mix;
    b[9] = (unsigned char)s->restart;
    b[10] = (unsigned char)s->beat;
    b[11] = (unsigned char)s->bar;
    b[12] = (unsigned char)(s->order_count >> 8);
    b[13] = (unsigned char)s->order_count;
    for (i = 0; i < 31 && s->title[i]; i++) b[16 + i] = s->title[i];
    for (i = 0; i < 31 && s->author[i]; i++) b[48 + i] = s->author[i];
    at = 80;
    for (i = 0; i < s->order_count; i++) b[at++] = s->orders[i];
    for (i = 1; i <= PH_MAX_INST; i++)
    {
        if (!ph_inst_used(s, i)) continue;
        ni++;
        b[at++] = (unsigned char)i;
        for (k = 0; k < 16; k++) b[at++] = (unsigned char)(k < 15 ? s->inst[i].name[k] : 0);
        b[at++] = PH_IF_COUNT;
        for (k = 0; k < PH_IF_COUNT; k++) { ph_put32(b + at, (unsigned int)s->inst[i].f[k]); at += 4; }
    }
    for (i = 0; i < PH_MAX_PATTERNS; i++)
    {
        if (!ph_pattern_used(s, i)) continue;
        np++;
        b[at++] = (unsigned char)i;
        b[at++] = s->plen[i];
        for (r = 0; r < s->plen[i]; r++)
            for (c = 0; c < PH_CHANNELS; c++)
            {
                cell = ph_cell(s, i, r, c);
                m = (cell[0] ? 1 : 0) | (cell[1] ? 2 : 0) | (cell[2] != PH_NO_VOL ? 4 : 0) | (cell[3] || cell[4] ? 8 : 0);
                b[at++] = (unsigned char)m;
                if (m & 1) b[at++] = cell[0];
                if (m & 2) b[at++] = cell[1];
                if (m & 4) b[at++] = cell[2];
                if (m & 8) { b[at++] = cell[3]; b[at++] = cell[4]; }
            }
    }
    b[14] = (unsigned char)np;
    b[15] = (unsigned char)ni;
    c93_save_file(path, b, at);
    return at;
}

/* Walks a file; writes into s only when s is not 0. Returns 1 when the whole file is valid. */
static int ph_parse(unsigned char *b, int len, PhSong *s)
{
    int at = 80, i, k, n, r, c, m, oc, np, ni, idx, rows, v;
    unsigned char *cell;
    if (len < 80 || b[0] != 'P' || b[1] != 'H' || b[2] != 'O' || b[3] != 'S') return 0;
    if (b[4] < 1 || b[4] > PH_FILE_VERSION || b[5] != PH_CHANNELS) return 0;
    oc = (b[12] << 8) | b[13];
    np = b[14];
    ni = b[15];
    if (oc < 1 || oc > PH_MAX_ORDERS || at + oc > len) return 0;
    if (s)
    {
        ph_song_init(s);
        s->speed = ph_clampi(b[6], 1, 31);
        s->bpm = ph_clampi(b[7], 32, 255);
        s->mix = ph_clampi(b[8], 0, 64);
        s->restart = b[9] < oc ? b[9] : 0;
        s->beat = b[10] ? b[10] : 4;
        s->bar = b[11] ? b[11] : 16;
        s->order_count = oc;
        memcpy(s->title, b + 16, 31);
        s->title[31] = 0;
        memcpy(s->author, b + 48, 31);
        s->author[31] = 0;
        for (i = 0; i < oc; i++) s->orders[i] = b[80 + i] < PH_MAX_PATTERNS ? b[80 + i] : 0;
    }
    at += oc;
    for (i = 0; i < ni; i++)
    {
        if (at + 18 > len) return 0;
        idx = b[at];
        n = b[at + 17];
        if (idx < 1 || idx > PH_MAX_INST || at + 18 + n * 4 > len) return 0;
        if (s)
        {
            memcpy(s->inst[idx].name, b + at + 1, 15);
            s->inst[idx].name[15] = 0;
            for (k = 0; k < n && k < PH_IF_COUNT; k++)
            {
                unsigned char *q = b + at + 18 + k * 4;
                v = (int)(((unsigned int)q[0] << 24) | ((unsigned int)q[1] << 16) | ((unsigned int)q[2] << 8) | q[3]);
                s->inst[idx].f[k] = v;
            }
            s->inst[idx].dirty = 1;
        }
        at += 18 + n * 4;
    }
    for (i = 0; i < np; i++)
    {
        if (at + 2 > len) return 0;
        idx = b[at];
        rows = b[at + 1];
        at += 2;
        if (idx >= PH_MAX_PATTERNS || rows < 1 || rows > PH_MAX_ROWS) return 0;
        if (s) s->plen[idx] = (unsigned char)rows;
        for (r = 0; r < rows; r++)
            for (c = 0; c < PH_CHANNELS; c++)
            {
                if (at >= len) return 0;
                m = b[at++];
                n = ((m & 1) != 0) + ((m & 2) != 0) + ((m & 4) != 0) + ((m & 8) ? 2 : 0);
                if (at + n > len) return 0;
                if (!s) { at += n; continue; }
                cell = ph_cell(s, idx, r, c);
                if (m & 1) cell[0] = b[at++];
                if (m & 2) cell[1] = b[at++];
                if (m & 4) cell[2] = b[at++];
                if (m & 8) { cell[3] = b[at++]; cell[4] = b[at++]; }
            }
    }
    return 1;
}

int ph_load(PhSong *s, const char *path)
{
    unsigned char *b;
    int len;
    if (!c93_file_exists(path)) return 0;
    len = (int)c93_file_size(path);
    if (len < 80 || len > PH_IO_SIZE) return 0;
    b = ph_iobuf();
    c93_load_file(path, b);
    if (!ph_parse(b, len, 0)) return 0;
    return ph_parse(b, len, s);
}
