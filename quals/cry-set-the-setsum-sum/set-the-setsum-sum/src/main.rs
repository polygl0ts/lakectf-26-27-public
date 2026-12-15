// https://www.trychroma.com/engineering/wal3#:~:text=Providing%20a%20cryptographic%20digest%20over%20all%20contents%20in%20the%20log

use set_the_setsum_sum::{Program, TARGET};

fn main() {
    let mut line = String::default();
    std::io::stdin().read_line(&mut line).unwrap();
    let login_token = line.trim().to_owned();
    line.clear();
    std::io::stdin().read_line(&mut line).unwrap();
    let raw = hex::decode(line.trim()).unwrap();
    let program: Program = rkyv::from_bytes::<_, rkyv::rancor::Error>(&raw).unwrap();
    if let Some(n) = program.run(&TARGET) {
        println!("Solved in {n} instructions, good job!");
        let client = reqwest::blocking::Client::new();

        let get_json_data = |builder: reqwest::blocking::RequestBuilder, field: &str| -> String {
            let response: serde_json::Value = builder
                .send()
                .expect("Request failed")
                .json()
                .expect("Request didn't return json");
            response
                .as_object()
                .expect("Invalid json")
                .get("data")
                .expect("No data")
                .as_object()
                .expect("Data not an object")
                .get(field)
                .expect("Field not found")
                .as_str()
                .expect("Not a string")
                .to_owned()
        };

        let auth_token = get_json_data(
            client
                .post("https://ctf.polygl0ts.ch/api/v1/auth/login")
                .json(&serde_json::json!({
                    "teamToken": login_token
                })),
            "authToken",
        );
        let user_id = get_json_data(
            client
                .get("https://ctf.polygl0ts.ch/api/v2/users/me")
                .bearer_auth(auth_token),
            "id",
        );

        let scorer_url = std::env::var("SCORER_URL").expect("No scorer url");
        let scorer_url = if scorer_url.contains("://") {
            scorer_url
        } else {
            format!("http://{scorer_url}")
        };
        println!(
            "{:?}",
            client
                .post(format!("{}/submit", scorer_url.trim_end_matches('/')))
                .bearer_auth(std::env::var("SCORER_SECRET").expect("No scorer secret"))
                .json(&serde_json::json!({
                    "userId": user_id,
                    "challengeId": "cry-set-the-setsum-sum",
                    "score": n,
                }))
                .send()
                .expect("Something went wrong submitting")
                .json::<serde_json::Value>()
                .expect("Got back invalid json")
        );
    } else {
        println!("Nope, better luck next time. Don't forget to test locally")
    }
}
