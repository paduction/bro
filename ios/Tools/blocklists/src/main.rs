//! Usage: bro-blocklists OUT.json LIST.txt...
//!
//! Converts filter lists to WebKit's content blocker rules (Safari's JSON
//! format: blocked requests, hidden elements), as Brave does on iOS.

use adblock::lists::{FilterSet, ParseOptions, RuleTypes};

fn main() {
    let args: Vec<String> = std::env::args().collect();
    if args.len() < 3 {
        eprintln!("Usage: bro-blocklists OUT.json LIST.txt...");
        std::process::exit(2);
    }
    // The conversion needs the filters' original text: debug mode keeps it.
    let mut set = FilterSet::new(true);
    for path in &args[2..] {
        let text = std::fs::read_to_string(path).expect("unreadable list");
        set.add_filter_list(
            text,
            ParseOptions {
                rule_types: RuleTypes::All,
                ..Default::default()
            },
        );
    }
    let (rules, used) = set.into_content_blocking().expect("conversion failed");
    eprintln!("{} rules from {} filters", rules.len(), used.len());
    let json = serde_json::to_string(&rules).expect("unserializable rules");
    std::fs::write(&args[1], json).expect("unwritable output");
}
