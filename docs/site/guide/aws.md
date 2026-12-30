# Use AWS

Call S3, DynamoDB, SQS and the other AWS services from an Eider program, and run Eider functions on Lambda. One package has a
typed client for every service; only the ones you import end up in your program. It finds your credentials where the AWS CLI does.

> **Warning:** [eider-aws](https://github.com/eider-lang/eider-aws) is alpha. Every client compiles, but most have not been called
> against AWS. Try the calls you need on a test account first. The TLS library under it has had no outside audit.

## Add it

```sh
eider new backup
cd backup
eider add aws
```

You import `aws.client` and the services you call. Their names are AWS's without dashes: `aws.s3`, `aws.dynamodb`,
`aws.secretsmanager`. Only Lambda is different: `aws.lambda_`.

## Set the region and the credentials

If `aws sts get-caller-identity` works in your terminal, your program works too. `client.load()` looks in the same places, in this
order:

1. the variables `AWS_ACCESS_KEY_ID`, `AWS_SECRET_ACCESS_KEY` and `AWS_SESSION_TOKEN`;
2. the profile in `~/.aws`, named by `AWS_PROFILE` or else `default`, also with single sign-on after `aws sso login`;
3. the role of the EKS service account, of the ECS task, or of the EC2 machine it runs on.

The region comes from `AWS_REGION` or the profile. Don't write keys into your program: on AWS, give the machine or the function a
role. Credentials are refreshed before they expire.

To choose in code: `cfg.with_region("eu-west-1")`, `cfg.with_timeout(time.seconds(10))`.

## Store a file in S3

```eider,ignore
import aws.client
import aws.s3

fn config() -> Result[client.Config, client.Error] uses io, fs {
    match client.load() {
        Ok(c) => Ok(c)
        Err(m) => Err(client.invalid(m))
    }
}

fn store_and_read(bucket: String) -> Result[List[u8], client.Error] uses net, io, clock, threads, fs {
    let files = match s3.new(config()?) {
        Ok(c) => c
        Err(m) => return Err(client.invalid(m))
    }
    let mut put = s3.new_put_object_request(bucket.copy(), String.from("notes/today.txt"))
    put.body = Some("buy tea".bytes())
    s3.put_object(files, put)?
    Ok(s3.get_object(files, s3.new_get_object_request(bucket, String.from("notes/today.txt")))?.body)
}
```

Every call has the same shape: a `new_...` function makes the input from what is required, you set the optional members as
`Some(...)`, and the result is a `Result`. `client.error_text(e)` is a line for your log, and `client.code(e)` is AWS's error
code, such as `NoSuchKey`.

Calls that fail for a passing reason, such as throttling or a dropped connection, are tried up to three times.

`get_object` holds the whole object in memory, up to 256 MiB. For larger ones, `aws.s3_transfer` moves files in parts, and
[streaming](https://github.com/eider-lang/eider-aws/blob/main/docs/reference.md#streaming) reads and sends a piece at a time.

## Work through a queue

This uses the `config` function from above:

```eider,ignore
import aws.sqs

fn work_through(queue_url: String) -> Result[(), client.Error] uses net, io, clock, threads, fs {
    let queue = match sqs.new(config()?) {
        Ok(c) => c
        Err(m) => return Err(client.invalid(m))
    }
    sqs.send_message(queue, sqs.new_send_message_request(queue_url.copy(), String.from("order 17")))?

    let mut ask = sqs.new_receive_message_request(queue_url.copy())
    ask.wait_time_seconds = Some(10)
    for m in sqs.receive_message(queue, ask)?.messages.unwrap_or(List.new()) {
        print(m.body.unwrap_or(String.from("")))
        // deleted only after the work is done: otherwise the queue hands it out again
        sqs.delete_message(queue, sqs.new_delete_message_request(queue_url.copy(), m.receipt_handle.unwrap()))?
    }
    Ok(())
}
```

> **Warning:** SQS can deliver a message more than once. Write the work so that doing it twice does no harm.

## Keep records in DynamoDB

DynamoDB has its own format for values. `aws.dynamodb_item` turns your types into it and back:

```eider,ignore
import std.serialization
import aws.client
import aws.dynamodb
import aws.dynamodb_item

@[derive(Serialize, Deserialize)]
type User = { id: String, visits: i64, email: Option[String] }

fn save_and_load(db: dynamodb.Client, u: User) -> Result[Option[User], client.Error] uses net, io, clock, threads, fs {
    let mut put = dynamodb.new_put_item_input(String.from("users"))
    put.item = dynamodb_item.to_item(u)?
    dynamodb.put_item(db, put)?

    let mut get = dynamodb.new_get_item_input(String.from("users"))
    get.key.insert(String.from("id"), dynamodb.AttributeValue_S(u.id))
    match dynamodb.get_item(db, get)?.item {
        Some(item) => Ok(Some(dynamodb_item.from_item[User](item)?))
        None => Ok(None)
    }
}
```

Make the client with `dynamodb.new(config()?)`, as for S3. The table `users` needs the string `id` as its key. An `Option` that is
`None` is left out of the item. For many items at once, `aws.dynamodb_batch` splits them up and sends again what DynamoDB didn't
take.

## Write a Lambda function

A Lambda function is a program that asks for the next event, answers it, and asks again. Add `json` to read the events:

```sh
eider add json
```

```eider,ignore
import std.error
import std.serialization
import std.utf8
import json
import aws.lambda_runtime

@[derive(Deserialize), serialization(unknown = "ignore")]
type Order = { product: String, amount: i64 }

@[derive(Serialize)]
type Price = { product: String, cents: i64 }

fn handle(event: List[u8]) -> Result[List[u8], String] {
    let read: Result[Order, serialization.Error] = json.from_bytes(event)
    match read {
        Ok(o) => Ok(json.to_bytes(Price(o.product, o.amount * 250)).unwrap())
        Err(e) => Err(utf8.lossy(serialization.error_text(e)))
    }
}

fn main() -> Result[(), error.Failure] uses io, net, clock, threads {
    let rt = lambda_runtime.from_env()?
    while true {
        let inv = lambda_runtime.next(rt)?
        match handle(inv.event.copy()) {
            Ok(body) => lambda_runtime.respond(rt, inv, body)?
            Err(m) => lambda_runtime.fail(rt, inv, "BadOrder", m)?
        }
    }
    Ok(())
}

test "an order is priced" {
    let out = handle(r#"{"product": "tea", "amount": 3}"#.bytes()).unwrap()
    assert String.from_bytes(out).unwrap() == r#"{"product":"tea","cents":750}"#.to_string()
}
```

`unknown = "ignore"` accepts events with more members than you use. `lambda_runtime.fail` reports the event as failed, and the
function goes on with the next one. Make clients for S3 and others once, before the loop, so that all events share them.

The test runs with `eider test main.ei`, without AWS.

### Deploy it

Lambda runs a file named `bootstrap` in its `provided.al2023` runtime. Build it as a static executable, and zip it:

```sh
eider build --target x86_64-linux-musl -o bootstrap
zip function.zip bootstrap
aws lambda create-function --function-name price --runtime provided.al2023 --handler bootstrap \
  --architectures x86_64 --role arn:aws:iam::123456789012:role/price --zip-file fileb://function.zip
```

The role needs permission for what the function calls. For a new version, build and zip again, then run `aws lambda
update-function-code --function-name price --zip-file fileb://function.zip`.

> **Note:** Build on a machine with the same processor type as the function. For ARM, that is `aarch64-linux-musl` and
> `--architectures arm64`. A program that calls AWS over HTTPS links a cryptography library that comes with your Eider, for your
> machine's type only.

[Static executables](../tooling/cross.md) says which packages the build needs.

## Try it without an account

The [AWS Emulator](https://docs.aws.amazon.com/emulator/latest/userguide/getting-started.html) runs AWS's services on your
machine. Point the program at its configuration, and change nothing in the code:

```sh
aws-emulator --telemetry off &
export AWS_CONFIG_FILE=~/.aws/emulator/9297/config
export AWS_SHARED_CREDENTIALS_FILE=~/.aws/emulator/9297/emulator_credentials
```

For any other stand-in, set `AWS_ENDPOINT_URL`, or `AWS_ENDPOINT_URL_S3` for one service.

## What doesn't work yet

- AWS IoT's data endpoint (`iotdataplane`), which only speaks TLS 1.2.
- Multi-region access points and directory buckets of S3.
- `aws.s3_transfer` moves one part at a time.

## Common errors

| Message | Cause, and what to do |
|---|---|
| `no region: set AWS_REGION or the profile's region` | Set `AWS_REGION`, or `region` in your profile in `~/.aws/config` |
| `credentials: no credentials found (...)` | None of the [places](#set-the-region-and-the-credentials) has any; the message lists what it tried. `aws sts get-caller-identity` shows if the AWS CLI finds some |
| `AWS_LAMBDA_RUNTIME_API is not set` | You started a Lambda function on your own machine. Test its `handle` function with `eider test` |
| `AccessDenied`, from `client.code(e)` | The role or user may not make this call. Add the permission in IAM |
| `NoSuchBucket`, `NoSuchKey` | The name is wrong, or the bucket is in another region or account |

## Next

- [eider-aws's reference](https://github.com/eider-lang/eider-aws/blob/main/docs/reference.md): every setting, streaming, DynamoDB
- [A Lambda function that writes to S3](https://github.com/eider-lang/eider-aws/tree/main/examples/lambda-s3)
- [Build a web service](services.md)
