// The Classic subset of Olsro's version 16 collection, cross-checked against
// iOpenPod's game-catalog.json. IDs identify builds, not display names. Some
// titles have a separate Video-only ID or ship in the Classic firmware.
const CLASSIC: &[&str] = &[
    "11070", "11071", "11072", "11800", "11802", "12100", "12102", "12104", "13100", "14003",
    "14006", "14008", "14020", "14024", "15010", "15012", "15014", "15032", "15035", "15036",
    "15038", "15040", "15042", "18000", "1D000", "20000", "20002", "21000", "21002", "21004",
    "21006", "21008", "22000", "22010", "22012", "22014", "22018", "22020", "22022", "23000",
    "24000", "24002", "25000", "25002", "33353", "50533", "66686", "77770", "88908",
];

pub fn is_classic(guid: &str) -> bool {
    CLASSIC.iter().any(|id| id.eq_ignore_ascii_case(guid))
}

#[test]
fn catalog_excludes_video_packages_and_demos() {
    assert_eq!(CLASSIC.len(), 49);
    assert!(CLASSIC.windows(2).all(|pair| pair[0] < pair[1]));
    assert!(is_classic("1d000"));
    for guid in [
        "11002", "1B200", "14005", "1C300", "50514", "12345", "12346",
    ] {
        assert!(!is_classic(guid));
    }
}
